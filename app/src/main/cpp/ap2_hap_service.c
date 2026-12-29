#include "ap2_hap_service.h"

#include <android/log.h>
#include <errno.h>
#include <plist/plist.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <openssl/crypto.h>

#include "ap2_hap_crypto.h"
#include "ap2_hap_session.h"
#include "ap2_hap_tlv8.h"
#include "ap2_buffered_rx.h"

#define TAG "AirPlayHAP"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

#define MAX_CONTROLLERS 16
#define MAX_HAP_FDS     16
#define HAP_REPLY_CAP   1024
#define HAP_FRAME_MAX   1024
#define HAP_FRAME_OVERHEAD (2 + AP2_HAP_TAG_LEN)

typedef struct {
    bool used;
    uint8_t id[AP2_HAP_ID_MAX];
    size_t id_len;
    uint8_t ltpk[AP2_HAP_KEY_LEN];
    uint8_t perm;
} controller_entry_t;

typedef struct {
    bool used;
    int fd;
    ap2_hap_ctx_t *ctx;
    bool encrypted;
    bool switch_pending;
    uint8_t enc_key[AP2_HAP_KEY_LEN];
    uint64_t enc_counter;
    uint8_t dec_key[AP2_HAP_KEY_LEN];
    uint64_t dec_counter;
    /* Decrypted plaintext staging buffer when a frame is larger than caller's buffer */
    uint8_t plain_buf[HAP_FRAME_MAX];
    size_t plain_off;
    size_t plain_len;
} hap_conn_slot_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_enabled = false;
static uint8_t g_id_seed[AP2_HAP_KEY_LEN];
static uint8_t g_id_pub[AP2_HAP_KEY_LEN];
static char g_pairing_id[AP2_HAP_ID_MAX + 1];
static char g_setup_code[16];
static char g_device_name[65];
static char g_device_id[24];
static char g_manufacturer[64];
static char g_serial[64];
static char g_firmware[32];
static bool g_has_admin = false;

static controller_entry_t g_controllers[MAX_CONTROLLERS];
static hap_conn_slot_t g_slots[MAX_HAP_FDS];
static __thread int t_current_fd = -1;
static char g_storage_path[512];
static struct AudioEngine *g_audio_engine = NULL;

void ap2_hap_service_set_audio_engine(struct AudioEngine *engine) {
    pthread_mutex_lock(&g_lock);
    g_audio_engine = engine;
    if (!engine) ap2_buffered_rx_stop();
    pthread_mutex_unlock(&g_lock);
}

int ap2_hap_service_handle_setup_103(const uint8_t *shk, size_t shk_len,
                                     int ct, int spf, int sample_rate,
                                     uint16_t *out_data_port,
                                     uint32_t *out_buf_size) {
    pthread_mutex_lock(&g_lock);
    struct AudioEngine *eng = g_enabled ? g_audio_engine : NULL;
    pthread_mutex_unlock(&g_lock);
    if (!eng || !out_data_port || !out_buf_size) return 0;

    uint16_t port = 0;
    if (ap2_buffered_rx_start(eng, shk, shk_len, ct, spf, sample_rate, &port) != 0) {
        LOGW("HAP SETUP type 103 failed to bind TCP port");
        return -1;
    }
    *out_data_port = port;
    *out_buf_size = 2097152U;  /* 2 MB buffer for faster response / lower latency */
    LOGI("HAP SETUP type 103 ready: dataPort=%u ct=%d spf=%d sr=%d shk_len=%zu",
         port, ct, spf, sample_rate, shk_len);
    return 1;
}

static void save_controllers_locked(void) {
    if (!g_storage_path[0]) return;
    FILE *f = fopen(g_storage_path, "wb");
    if (!f) {
        LOGW("Failed to open %s for write", g_storage_path);
        return;
    }
    fwrite(g_controllers, sizeof(g_controllers), 1, f);
    fclose(f);
}

static void load_controllers_locked(void) {
    if (!g_storage_path[0]) return;
    FILE *f = fopen(g_storage_path, "rb");
    if (!f) return;
    controller_entry_t tmp[MAX_CONTROLLERS];
    if (fread(tmp, sizeof(tmp), 1, f) == 1) {
        memcpy(g_controllers, tmp, sizeof(g_controllers));
        g_has_admin = false;
        int count = 0;
        for (int i = 0; i < MAX_CONTROLLERS; i++) {
            if (g_controllers[i].used && g_controllers[i].id_len > 0 &&
                g_controllers[i].id_len <= AP2_HAP_ID_MAX) {
                count++;
                if (g_controllers[i].perm & 1) g_has_admin = true;
            } else {
                memset(&g_controllers[i], 0, sizeof(g_controllers[i]));
            }
        }
        LOGI("Loaded %d HomeKit controller(s) from disk (has_admin=%d)", count, g_has_admin ? 1 : 0);
    }
    fclose(f);
}

static void make_le_nonce(uint64_t counter, uint8_t nonce[AP2_HAP_NONCE_LEN]) {
    memset(nonce, 0, 4);
    for (int i = 0; i < 8; i++) nonce[4 + i] = (uint8_t)(counter >> (8 * i));
}

static int store_controller_cb(void *user,
                               const uint8_t *id, size_t id_len,
                               const uint8_t ltpk[AP2_HAP_KEY_LEN],
                               uint8_t perm) {
    (void)user;
    if (!id || id_len == 0 || id_len > AP2_HAP_ID_MAX) return -1;
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        if (g_controllers[i].used && g_controllers[i].id_len == id_len &&
            memcmp(g_controllers[i].id, id, id_len) == 0) {
            memcpy(g_controllers[i].ltpk, ltpk, AP2_HAP_KEY_LEN);
            g_controllers[i].perm = perm;
            if (perm & 1) g_has_admin = true;
            save_controllers_locked();
            LOGI("Updated paired HomeKit controller (%.*s)", (int)id_len, (const char *)id);
            return 0;
        }
    }
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        if (!g_controllers[i].used) {
            g_controllers[i].used = true;
            g_controllers[i].id_len = id_len;
            memcpy(g_controllers[i].id, id, id_len);
            memcpy(g_controllers[i].ltpk, ltpk, AP2_HAP_KEY_LEN);
            g_controllers[i].perm = perm;
            if (perm & 1) g_has_admin = true;
            save_controllers_locked();
            LOGI("Stored paired HomeKit controller (%.*s, perm=%u)", (int)id_len, (const char *)id, perm);
            return 0;
        }
    }
    return -1;
}

static bool find_controller_cb(void *user,
                               const uint8_t *id, size_t id_len,
                               uint8_t ltpk_out[AP2_HAP_KEY_LEN],
                               uint8_t *perm_out) {
    (void)user;
    if (!id || id_len == 0 || id_len > AP2_HAP_ID_MAX) return false;
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        if (g_controllers[i].used && g_controllers[i].id_len == id_len &&
            memcmp(g_controllers[i].id, id, id_len) == 0) {
            if (ltpk_out) memcpy(ltpk_out, g_controllers[i].ltpk, AP2_HAP_KEY_LEN);
            if (perm_out) *perm_out = g_controllers[i].perm;
            return true;
        }
    }
    return false;
}

static void wipe_slot(hap_conn_slot_t *s) {
    if (!s) return;
    if (s->ctx) ap2_hap_ctx_free(s->ctx);
    OPENSSL_cleanse(s, sizeof(*s));
}

static hap_conn_slot_t *find_slot_locked(int fd) {
    if (fd < 0) return NULL;
    for (int i = 0; i < MAX_HAP_FDS; i++) {
        if (g_slots[i].used && g_slots[i].fd == fd) return &g_slots[i];
    }
    return NULL;
}

static hap_conn_slot_t *get_or_create_slot_locked(int fd) {
    hap_conn_slot_t *s = find_slot_locked(fd);
    if (s) return s;
    for (int i = 0; i < MAX_HAP_FDS; i++) {
        if (!g_slots[i].used) {
            memset(&g_slots[i], 0, sizeof(g_slots[i]));
            g_slots[i].used = true;
            g_slots[i].fd = fd;
            ap2_hap_config_t cfg;
            memset(&cfg, 0, sizeof(cfg));
            cfg.identity_seed = g_id_seed;
            cfg.pairing_id = g_pairing_id;
            cfg.setup_code = g_setup_code;
            cfg.has_admin = g_has_admin;
            cfg.on_store = store_controller_cb;
            cfg.on_find = find_controller_cb;
            g_slots[i].ctx = ap2_hap_ctx_new(&cfg);
            if (!g_slots[i].ctx) {
                g_slots[i].used = false;
                return NULL;
            }
            return &g_slots[i];
        }
    }
    return NULL;
}

void ap2_hap_service_configure(bool enabled,
                               const uint8_t *identity_seed, size_t seed_len,
                               const char *pairing_id,
                               const char *setup_code,
                               const char *device_name,
                               const char *device_id,
                               const char *manufacturer,
                               const char *serial,
                               const char *firmware,
                               bool has_admin) {
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < MAX_HAP_FDS; i++) {
        if (g_slots[i].used) wipe_slot(&g_slots[i]);
    }
    g_enabled = enabled;
    if (!enabled) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (!identity_seed || seed_len != AP2_HAP_KEY_LEN || !pairing_id || !setup_code) {
        LOGW("HAP service configure missing required parameters");
        g_enabled = false;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    memcpy(g_id_seed, identity_seed, AP2_HAP_KEY_LEN);
    if (ap2_hap_ed25519_pubkey(g_id_seed, g_id_pub) != 0) {
        LOGW("Failed to derive Ed25519 public key");
        g_enabled = false;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    strncpy(g_pairing_id, pairing_id, sizeof(g_pairing_id) - 1);
    strncpy(g_setup_code, setup_code, sizeof(g_setup_code) - 1);
    strncpy(g_device_name, device_name ? device_name : "Speaker", sizeof(g_device_name) - 1);
    strncpy(g_device_id, device_id ? device_id : "00:00:00:00:00:00", sizeof(g_device_id) - 1);
    strncpy(g_manufacturer, manufacturer ? manufacturer : "AirPlay Android", sizeof(g_manufacturer) - 1);
    strncpy(g_serial, serial ? serial : "000000000000", sizeof(g_serial) - 1);
    strncpy(g_firmware, firmware ? firmware : "1.0.0", sizeof(g_firmware) - 1);
    g_has_admin = false;
    load_controllers_locked();
    if (has_admin) g_has_admin = true;
    LOGI("HAP pairing service ready (pi=%s, name=%s, has_admin=%d)",
         g_pairing_id, g_device_name, g_has_admin ? 1 : 0);
    pthread_mutex_unlock(&g_lock);
}

bool ap2_hap_service_enabled(void) {
    pthread_mutex_lock(&g_lock);
    bool en = g_enabled;
    pthread_mutex_unlock(&g_lock);
    return en;
}

bool ap2_hap_service_has_admin(void) {
    pthread_mutex_lock(&g_lock);
    bool ha = g_has_admin;
    pthread_mutex_unlock(&g_lock);
    return ha;
}

void ap2_hap_service_set_storage_path(const char *path) {
    pthread_mutex_lock(&g_lock);
    if (path && path[0]) {
        strncpy(g_storage_path, path, sizeof(g_storage_path) - 1);
        g_storage_path[sizeof(g_storage_path) - 1] = '\0';
    } else {
        g_storage_path[0] = '\0';
    }
    pthread_mutex_unlock(&g_lock);
}

void ap2_hap_service_clear_controllers(void) {
    pthread_mutex_lock(&g_lock);
    memset(g_controllers, 0, sizeof(g_controllers));
    g_has_admin = false;
    if (g_storage_path[0]) remove(g_storage_path);
    LOGI("Cleared all stored HomeKit controllers");
    pthread_mutex_unlock(&g_lock);
}

int ap2_hap_service_get_pk_hex(char out[65]) {
    if (!out) return 0;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < AP2_HAP_KEY_LEN; i++) {
        out[2 * i] = hex[g_id_pub[i] >> 4];
        out[2 * i + 1] = hex[g_id_pub[i] & 0x0F];
    }
    out[64] = '\0';
    pthread_mutex_unlock(&g_lock);
    return 1;
}

void ap2_hap_service_set_current_fd(int fd) {
    t_current_fd = fd;
}

void ap2_hap_service_close_fd(int fd) {
    pthread_mutex_lock(&g_lock);
    hap_conn_slot_t *s = find_slot_locked(fd);
    if (s) {
        LOGI("HAP connection closed (fd=%d, encrypted=%d)", fd, s->encrypted ? 1 : 0);
        wipe_slot(s);
    }
    pthread_mutex_unlock(&g_lock);
}

static int recv_exact(int fd, uint8_t *dst, size_t len) {
    size_t got = 0;
    while (got < len) {
        ssize_t r = recv(fd, dst + got, len - got, 0);
        if (r == 0) return 0;
        if (r < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (got == 0) return -1;
                continue;
            }
            return -1;
        }
        got += (size_t)r;
    }
    return 1;
}

static int send_exact(int fd, const uint8_t *src, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t r = send(fd, src + sent, len - sent, 0);
        if (r < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return -1;
        }
        sent += (size_t)r;
    }
    return (int)sent;
}

int ap2_hap_service_recv(int fd, void *buf, size_t cap) {
    if (!buf || cap == 0) return 0;

    bool is_enc = false;
    uint8_t dec_key[AP2_HAP_KEY_LEN];
    uint64_t dec_counter = 0;

    pthread_mutex_lock(&g_lock);
    hap_conn_slot_t *s = g_enabled ? find_slot_locked(fd) : NULL;
    if (s && s->encrypted) {
        if (s->plain_off < s->plain_len) {
            size_t take = s->plain_len - s->plain_off;
            if (take > cap) take = cap;
            memcpy(buf, s->plain_buf + s->plain_off, take);
            s->plain_off += take;
            if (s->plain_off >= s->plain_len) {
                s->plain_off = 0;
                s->plain_len = 0;
            }
            pthread_mutex_unlock(&g_lock);
            return (int)take;
        }
        is_enc = true;
        memcpy(dec_key, s->dec_key, AP2_HAP_KEY_LEN);
        dec_counter = s->dec_counter;
    }
    pthread_mutex_unlock(&g_lock);

    if (!is_enc) {
        return (int)recv(fd, buf, cap, 0);
    }

    uint8_t hdr[2];
    int rr = recv_exact(fd, hdr, 2);
    if (rr <= 0) return rr;

    size_t frame_len = (size_t)hdr[0] | ((size_t)hdr[1] << 8);
    if (frame_len == 0 || frame_len > HAP_FRAME_MAX) {
        LOGW("HAP recv invalid frame_len=%zu (fd=%d)", frame_len, fd);
        errno = EPROTO;
        return -1;
    }

    uint8_t cipher[HAP_FRAME_MAX + AP2_HAP_TAG_LEN];
    rr = recv_exact(fd, cipher, frame_len + AP2_HAP_TAG_LEN);
    if (rr <= 0) return rr;

    uint8_t nonce[AP2_HAP_NONCE_LEN];
    make_le_nonce(dec_counter, nonce);

    uint8_t plain[HAP_FRAME_MAX];
    if (ap2_hap_aead_open_aad(dec_key, nonce, hdr, 2, cipher, frame_len,
                              cipher + frame_len, plain) != 0) {
        LOGW("HAP decrypt failed on fd=%d (counter=%llu, len=%zu)",
             fd, (unsigned long long)dec_counter, frame_len);
        OPENSSL_cleanse(dec_key, sizeof(dec_key));
        errno = EPROTO;
        return -1;
    }
    OPENSSL_cleanse(dec_key, sizeof(dec_key));

    size_t take = frame_len < cap ? frame_len : cap;
    memcpy(buf, plain, take);

    pthread_mutex_lock(&g_lock);
    s = find_slot_locked(fd);
    if (s) {
        s->dec_counter = dec_counter + 1;
        if (take < frame_len) {
            memcpy(s->plain_buf, plain + take, frame_len - take);
            s->plain_off = 0;
            s->plain_len = frame_len - take;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return (int)take;
}

int ap2_hap_service_send(int fd, const void *buf, size_t len) {
    if (!buf || len == 0) return 0;

    bool is_enc = false;
    bool pending = false;
    uint8_t enc_key[AP2_HAP_KEY_LEN];
    uint64_t enc_counter = 0;

    pthread_mutex_lock(&g_lock);
    hap_conn_slot_t *s = g_enabled ? find_slot_locked(fd) : NULL;
    if (s) {
        is_enc = s->encrypted;
        pending = s->switch_pending;
        if (is_enc) {
            memcpy(enc_key, s->enc_key, AP2_HAP_KEY_LEN);
            enc_counter = s->enc_counter;
        }
    }
    pthread_mutex_unlock(&g_lock);

    if (!is_enc) {
        int rc = send_exact(fd, (const uint8_t *)buf, len);
        if (rc >= 0 && pending) {
            pthread_mutex_lock(&g_lock);
            s = find_slot_locked(fd);
            if (s && s->switch_pending) {
                s->encrypted = true;
                s->switch_pending = false;
                LOGI("HAP channel encrypted on fd=%d", fd);
            }
            pthread_mutex_unlock(&g_lock);
        }
        return rc;
    }

    const uint8_t *src = (const uint8_t *)buf;
    size_t off = 0;
    uint8_t frame[2 + HAP_FRAME_MAX + AP2_HAP_TAG_LEN];
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > HAP_FRAME_MAX) chunk = HAP_FRAME_MAX;
        frame[0] = (uint8_t)(chunk & 0xFF);
        frame[1] = (uint8_t)((chunk >> 8) & 0xFF);
        uint8_t nonce[AP2_HAP_NONCE_LEN];
        make_le_nonce(enc_counter, nonce);
        if (ap2_hap_aead_seal_aad(enc_key, nonce, frame, 2,
                                  src + off, chunk,
                                  frame + 2, frame + 2 + chunk) != 0) {
            OPENSSL_cleanse(enc_key, sizeof(enc_key));
            return -1;
        }
        if (send_exact(fd, frame, 2 + chunk + AP2_HAP_TAG_LEN) < 0) {
            OPENSSL_cleanse(enc_key, sizeof(enc_key));
            return -1;
        }
        enc_counter++;
        off += chunk;
    }
    OPENSSL_cleanse(enc_key, sizeof(enc_key));

    pthread_mutex_lock(&g_lock);
    s = find_slot_locked(fd);
    if (s) s->enc_counter = enc_counter;
    pthread_mutex_unlock(&g_lock);
    return (int)len;
}

static void maybe_arm_encryption_locked(hap_conn_slot_t *s) {
    if (!s || !s->ctx || s->encrypted) return;
    if (ap2_hap_ctx_established(s->ctx)) {
        memcpy(s->enc_key, ap2_hap_ctx_encrypt_key(s->ctx), AP2_HAP_KEY_LEN);
        memcpy(s->dec_key, ap2_hap_ctx_decrypt_key(s->ctx), AP2_HAP_KEY_LEN);
        s->enc_counter = 0;
        s->dec_counter = 0;
        s->switch_pending = true;
        LOGI("HAP pairing established on fd=%d — encrypting after this reply", s->fd);
    }
}

int ap2_hap_service_intercept_ap2(int fd, const uint8_t *buf, size_t len) {
    if (!buf || len < 6 || !ap2_hap_service_enabled()) return 0;

    static const char *kMethods[] = {
        "SETPEERS ", "SETPEERSX ", "FLUSHBUFFERED ",
        "SETRATEANCHORTIME ", "LOUDNESSNORMALIZATION ", NULL
    };
    const char *matched = NULL;
    for (int i = 0; kMethods[i]; i++) {
        size_t ml = strlen(kMethods[i]);
        if (len >= ml && memcmp(buf, kMethods[i], ml) == 0) {
            matched = kMethods[i];
            break;
        }
    }
    if (!matched) return 0;

    /* Accumulate full header (up to \r\n\r\n) */
    uint8_t acc[2048];
    size_t have = len < sizeof(acc) - 1 ? len : sizeof(acc) - 1;
    memcpy(acc, buf, have);
    acc[have] = '\0';

    const char *hdr_end = strstr((const char *)acc, "\r\n\r\n");
    while (!hdr_end && have < sizeof(acc) - 1) {
        int r = ap2_hap_service_recv(fd, acc + have, sizeof(acc) - 1 - have);
        if (r <= 0) break;
        have += (size_t)r;
        acc[have] = '\0';
        hdr_end = strstr((const char *)acc, "\r\n\r\n");
    }

    int content_len = 0;
    const char *cl = strcasestr((const char *)acc, "Content-Length:");
    if (cl && (!hdr_end || cl < hdr_end)) {
        cl += strlen("Content-Length:");
        while (*cl == ' ' || *cl == '\t') cl++;
        content_len = atoi(cl);
    }

    int cseq = -1;
    const char *cs = strcasestr((const char *)acc, "CSeq:");
    if (cs && (!hdr_end || cs < hdr_end)) {
        cs += strlen("CSeq:");
        while (*cs == ' ' || *cs == '\t') cs++;
        cseq = atoi(cs);
    }

    /* Read request body (keep up to 4 KiB for FLUSHBUFFERED / SETRATEANCHORTIME). */
    bool need_body = (strcmp(matched, "FLUSHBUFFERED ") == 0 ||
                      strcmp(matched, "SETRATEANCHORTIME ") == 0);
    uint8_t body_buf[4096];
    size_t body_len = 0;
    if (hdr_end && content_len > 0) {
        size_t body_start = (size_t)(hdr_end + 4 - (const char *)acc);
        size_t body_have = have > body_start ? (have - body_start) : 0;
        if (need_body && content_len <= (int)sizeof(body_buf)) {
            size_t copy_n = body_have <= (size_t)content_len ? body_have : (size_t)content_len;
            memcpy(body_buf, acc + body_start, copy_n);
            body_len = copy_n;
            while (body_len < (size_t)content_len) {
                int r = ap2_hap_service_recv(fd, body_buf + body_len,
                                             (size_t)content_len - body_len);
                if (r <= 0) break;
                body_len += (size_t)r;
            }
        } else {
            uint8_t sink[1024];
            while (body_have < (size_t)content_len) {
                size_t want = (size_t)content_len - body_have;
                if (want > sizeof(sink)) want = sizeof(sink);
                int r = ap2_hap_service_recv(fd, sink, want);
                if (r <= 0) break;
                body_have += (size_t)r;
            }
        }
    }

    if (need_body && body_len > 0) {
        plist_t root = NULL;
        plist_from_bin((const char *)body_buf, (uint32_t)body_len, &root);
        if (root && plist_get_node_type(root) == PLIST_DICT) {
            if (strcmp(matched, "FLUSHBUFFERED ") == 0) {
                plist_t from_seq = plist_dict_get_item(root, "flushFromSeq");
                plist_t until_seq_node = plist_dict_get_item(root, "flushUntilSeq");
                plist_t until_ts_node = plist_dict_get_item(root, "flushUntilTS");
                uint64_t until_seq = 0, until_ts = 0;
                int has_seq = 0, has_ts = 0;
                if (until_seq_node && plist_get_node_type(until_seq_node) == PLIST_UINT) {
                    plist_get_uint_val(until_seq_node, &until_seq);
                    has_seq = 1;
                }
                if (until_ts_node && plist_get_node_type(until_ts_node) == PLIST_UINT) {
                    plist_get_uint_val(until_ts_node, &until_ts);
                    has_ts = 1;
                }
                if (!from_seq) {
                    ap2_buffered_rx_flush(has_seq, (uint32_t)until_seq,
                                          has_ts, (uint32_t)until_ts);
                } else {
                    LOGI("HAP deferred FLUSHBUFFERED ignored (untilSeq=%llu untilTS=%llu)",
                         (unsigned long long)until_seq, (unsigned long long)until_ts);
                }
            } else if (strcmp(matched, "SETRATEANCHORTIME ") == 0) {
                plist_t rate_node = plist_dict_get_item(root, "rate");
                int playing = -1;
                if (rate_node) {
                    plist_type rt = plist_get_node_type(rate_node);
                    if (rt == PLIST_UINT) {
                        uint64_t rv = 0;
                        plist_get_uint_val(rate_node, &rv);
                        playing = (rv != 0) ? 1 : 0;
                    } else if (rt == PLIST_REAL) {
                        double rv = 0.0;
                        plist_get_real_val(rate_node, &rv);
                        playing = (rv != 0.0) ? 1 : 0;
                    }
                }
                if (playing >= 0) {
                    ap2_buffered_rx_set_rate(playing);
                }
            }
        }
        if (root) plist_free(root);
    }

    char reply[160];
    int rlen = (cseq >= 0)
        ? snprintf(reply, sizeof(reply),
                   "RTSP/1.0 200 OK\r\nCSeq: %d\r\nServer: AirTunes/366.0\r\n\r\n", cseq)
        : snprintf(reply, sizeof(reply),
                   "RTSP/1.0 200 OK\r\nServer: AirTunes/366.0\r\n\r\n");
    if (rlen > 0) {
        ap2_hap_service_send(fd, reply, (size_t)rlen);
    }
    LOGI("HAP intercepted AP2 method %s(CSeq=%d, body=%d) -> 200 OK",
         matched, cseq, content_len);
    return 1;
}

int ap2_hap_service_handle_pair_setup(const uint8_t *in, size_t in_len,
                                      uint8_t **out_buf, size_t *out_len) {
    if (!in || in_len == 0 || !out_buf || !out_len) return -1;
    int fd = t_current_fd;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    hap_conn_slot_t *s = get_or_create_slot_locked(fd >= 0 ? fd : 0);
    if (!s || !s->ctx) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    uint8_t *buf = (uint8_t *)calloc(1, HAP_REPLY_CAP);
    if (!buf) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    size_t len = 0;
    LOGI("HAP /pair-setup fd=%d (in_len=%zu, first=%02x %02x %02x)",
         s->fd, in_len, in[0], in_len > 1 ? in[1] : 0, in_len > 2 ? in[2] : 0);
    int rc = ap2_hap_handle_pair_setup(s->ctx, in, in_len, buf, HAP_REPLY_CAP, &len);
    if (rc == 0 && len > 0) {
        maybe_arm_encryption_locked(s);
    }
    pthread_mutex_unlock(&g_lock);
    if (rc != 0 || len == 0) {
        LOGW("HAP /pair-setup failed (in_len=%zu, rc=%d)", in_len, rc);
        free(buf);
        return -1;
    }
    LOGI("HAP /pair-setup handled (in=%zu -> out=%zu bytes)", in_len, len);
    *out_buf = buf;
    *out_len = len;
    return 1;
}

int ap2_hap_service_handle_pair_verify(const uint8_t *in, size_t in_len,
                                       uint8_t **out_buf, size_t *out_len) {
    if (!in || in_len == 0 || !out_buf || !out_len) return -1;
    int fd = t_current_fd;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    hap_conn_slot_t *s = get_or_create_slot_locked(fd >= 0 ? fd : 0);
    if (!s || !s->ctx) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    uint8_t *buf = (uint8_t *)calloc(1, HAP_REPLY_CAP);
    if (!buf) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    size_t len = 0;
    LOGI("HAP /pair-verify fd=%d (in_len=%zu, first=%02x %02x %02x)",
         s->fd, in_len, in[0], in_len > 1 ? in[1] : 0, in_len > 2 ? in[2] : 0);
    int rc = ap2_hap_handle_pair_verify(s->ctx, in, in_len, buf, HAP_REPLY_CAP, &len);
    if (rc == 0 && len > 0) {
        maybe_arm_encryption_locked(s);
    }
    pthread_mutex_unlock(&g_lock);
    if (rc != 0 || len == 0) {
        LOGW("HAP /pair-verify failed (in_len=%zu, rc=%d)", in_len, rc);
        free(buf);
        return -1;
    }
    LOGI("HAP /pair-verify handled (in=%zu -> out=%zu bytes)", in_len, len);
    *out_buf = buf;
    *out_len = len;
    return 1;
}

int ap2_hap_service_handle_info(uint8_t **out_buf, size_t *out_len) {
    if (!out_buf || !out_len) return -1;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    uint64_t features = ((uint64_t)0x1C340ULL << 32) | 0x401D4A00ULL;
    uint32_t status_flags = 0x4U | (g_has_admin ? 0x400U : 0U);

    plist_t root = plist_new_dict();
    plist_dict_set_item(root, "deviceid", plist_new_string(g_device_id));
    plist_dict_set_item(root, "deviceID", plist_new_string(g_device_id));
    plist_dict_set_item(root, "features", plist_new_uint(features));
    plist_dict_set_item(root, "model", plist_new_string("AirPlaySpeaker1,1"));
    plist_dict_set_item(root, "protovers", plist_new_string("1.1"));
    plist_dict_set_item(root, "protocolVersion", plist_new_string("1.1"));
    plist_dict_set_item(root, "srcvers", plist_new_string("366.0"));
    plist_dict_set_item(root, "sourceVersion", plist_new_string("366.0"));
    plist_dict_set_item(root, "vv", plist_new_uint(2));
    plist_dict_set_item(root, "statusFlags", plist_new_uint(status_flags));
    plist_dict_set_item(root, "pk", plist_new_data((const char *)g_id_pub, AP2_HAP_KEY_LEN));
    plist_dict_set_item(root, "pi", plist_new_string(g_pairing_id));
    plist_dict_set_item(root, "name", plist_new_string(g_device_name));
    plist_dict_set_item(root, "manufacturer", plist_new_string(g_manufacturer));
    plist_dict_set_item(root, "serialNumber", plist_new_string(g_serial));
    plist_dict_set_item(root, "firmwareRevision", plist_new_string(g_firmware));
    plist_dict_set_item(root, "build", plist_new_string(g_firmware));
    plist_dict_set_item(root, "keepAliveLowPower", plist_new_bool(1));
    plist_dict_set_item(root, "keepAliveSendStatsAsBody", plist_new_bool(1));
    plist_dict_set_item(root, "sdk", plist_new_string("AirPlay;2.0.2"));
    plist_dict_set_item(root, "firmwareBuildDate", plist_new_string(__DATE__));
    plist_dict_set_item(root, "initialVolume", plist_new_real(-15.0));

    plist_t af_arr = plist_new_array();
    plist_t af = plist_new_dict();
    plist_dict_set_item(af, "type", plist_new_uint(96));
    plist_dict_set_item(af, "audioInputFormats", plist_new_uint(0x01000000));
    plist_dict_set_item(af, "audioOutputFormats", plist_new_uint(0x01000000));
    plist_array_append_item(af_arr, af);
    plist_dict_set_item(root, "audioFormats", af_arr);

    plist_t al_arr = plist_new_array();
    plist_t al1 = plist_new_dict();
    plist_dict_set_item(al1, "type", plist_new_uint(96));
    plist_dict_set_item(al1, "audioType", plist_new_uint(100));
    plist_dict_set_item(al1, "inputLatencyMicros", plist_new_uint(0));
    plist_dict_set_item(al1, "outputLatencyMicros", plist_new_uint(0));
    plist_array_append_item(al_arr, al1);
    plist_t al2 = plist_new_dict();
    plist_dict_set_item(al2, "type", plist_new_uint(103));
    plist_dict_set_item(al2, "audioType", plist_new_uint(100));
    plist_dict_set_item(al2, "inputLatencyMicros", plist_new_uint(0));
    plist_dict_set_item(al2, "outputLatencyMicros", plist_new_uint(0));
    plist_array_append_item(al_arr, al2);
    plist_dict_set_item(root, "audioLatencies", al_arr);

    plist_t sf = plist_new_dict();
    plist_dict_set_item(sf, "audioStream", plist_new_uint(1ULL << 18));
    plist_dict_set_item(sf, "bufferStream", plist_new_uint((1ULL << 18) | (1ULL << 22)));
    plist_dict_set_item(root, "supportedFormats", sf);

    char *bin = NULL;
    uint32_t bin_len = 0;
    plist_to_bin(root, &bin, &bin_len);
    plist_free(root);
    pthread_mutex_unlock(&g_lock);

    if (!bin || bin_len == 0) return -1;
    LOGI("HAP /info served (%u bytes, statusFlags=0x%x)", bin_len, status_flags);
    *out_buf = (uint8_t *)bin;
    *out_len = (size_t)bin_len;
    return 1;
}

int ap2_hap_service_handle_configure(const uint8_t *in, size_t in_len,
                                     uint8_t **out_buf, size_t *out_len) {
    if (!out_buf || !out_len) return -1;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    if (in && in_len > 0) {
        plist_t req = NULL;
        plist_from_bin((const char *)in, (uint32_t)in_len, &req);
        if (req && plist_get_node_type(req) == PLIST_DICT) {
            plist_t cfg_dict = plist_dict_get_item(req, "ConfigurationDictionary");
            plist_t src = (cfg_dict && plist_get_node_type(cfg_dict) == PLIST_DICT) ? cfg_dict : req;
            plist_t nm = plist_dict_get_item(src, "Device_Name");
            if (!nm) nm = plist_dict_get_item(src, "name");
            if (nm && plist_get_node_type(nm) == PLIST_STRING) {
                char *s = NULL;
                plist_get_string_val(nm, &s);
                if (s && s[0]) {
                    strncpy(g_device_name, s, sizeof(g_device_name) - 1);
                    LOGI("HAP /configure updated name -> %s", g_device_name);
                }
                free(s);
            }
        }
        if (req) plist_free(req);
    }

    plist_t root = plist_new_dict();
    plist_dict_set_item(root, "Identifier", plist_new_string(g_pairing_id));
    plist_dict_set_item(root, "PublicKey", plist_new_data((const char *)g_id_pub, AP2_HAP_KEY_LEN));
    plist_dict_set_item(root, "Device_Name", plist_new_string(g_device_name));
    plist_dict_set_item(root, "Enable_HK_Access_Control", plist_new_bool(g_has_admin ? 1 : 0));
    plist_dict_set_item(root, "Access_Control_Level", plist_new_uint(0));

    char *bin = NULL;
    uint32_t bin_len = 0;
    plist_to_bin(root, &bin, &bin_len);
    plist_free(root);
    pthread_mutex_unlock(&g_lock);

    if (!bin || bin_len == 0) return -1;
    LOGI("HAP /configure served (%u bytes, pi=%s)", bin_len, g_pairing_id);
    *out_buf = (uint8_t *)bin;
    *out_len = (size_t)bin_len;
    return 1;
}

int ap2_hap_service_handle_pairings(const char *url,
                                    const uint8_t *in, size_t in_len,
                                    uint8_t **out_buf, size_t *out_len) {
    if (!out_buf || !out_len) return -1;
    pthread_mutex_lock(&g_lock);
    if (!g_enabled) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    uint8_t method = 0;
    if (!in || ap2_tlv8_find_u8(in, in_len, HAP_TLV_METHOD, &method) != 0) {
        if (url && strstr(url, "/pair-add")) method = 3;
        else if (url && strstr(url, "/pair-remove")) method = 4;
        else if (url && strstr(url, "/pair-list")) method = 5;
    }

    uint8_t *buf = (uint8_t *)calloc(1, HAP_REPLY_CAP);
    if (!buf) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    size_t off = 0;
    ap2_tlv8_append_u8(buf, HAP_REPLY_CAP, &off, HAP_TLV_STATE, 2);

    if (method == 3 && in && in_len > 0) {
        /* Add Pairing */
        uint8_t cid[AP2_HAP_ID_MAX], cpk[AP2_HAP_KEY_LEN];
        size_t cid_len = 0, cpk_len = 0;
        uint8_t perm = 1;
        ap2_tlv8_find_u8(in, in_len, HAP_TLV_PERMISSIONS, &perm);
        if (ap2_tlv8_find(in, in_len, HAP_TLV_IDENTIFIER, cid, sizeof(cid), &cid_len) == 0 &&
            ap2_tlv8_find(in, in_len, HAP_TLV_PUBLIC_KEY, cpk, sizeof(cpk), &cpk_len) == 0 &&
            cid_len > 0 && cpk_len == AP2_HAP_KEY_LEN) {
            if (store_controller_cb(NULL, cid, cid_len, cpk, perm) == 0) {
                LOGI("HAP /pair-add OK (%.*s, perm=%u)", (int)cid_len, (const char *)cid, perm);
            } else {
                ap2_tlv8_append_u8(buf, HAP_REPLY_CAP, &off, HAP_TLV_ERROR, HAP_ERR_MAX_PEERS);
            }
        } else {
            ap2_tlv8_append_u8(buf, HAP_REPLY_CAP, &off, HAP_TLV_ERROR, HAP_ERR_UNKNOWN);
        }
    } else if (method == 4 && in && in_len > 0) {
        /* Remove Pairing */
        uint8_t cid[AP2_HAP_ID_MAX];
        size_t cid_len = 0;
        if (ap2_tlv8_find(in, in_len, HAP_TLV_IDENTIFIER, cid, sizeof(cid), &cid_len) == 0 && cid_len > 0) {
            for (int i = 0; i < MAX_CONTROLLERS; i++) {
                if (g_controllers[i].used && g_controllers[i].id_len == cid_len &&
                    memcmp(g_controllers[i].id, cid, cid_len) == 0) {
                    memset(&g_controllers[i], 0, sizeof(g_controllers[i]));
                    LOGI("HAP /pair-remove OK (%.*s)", (int)cid_len, (const char *)cid);
                }
            }
            g_has_admin = false;
            for (int i = 0; i < MAX_CONTROLLERS; i++) {
                if (g_controllers[i].used && (g_controllers[i].perm & 1)) g_has_admin = true;
            }
            save_controllers_locked();
        }
    } else if (method == 5) {
        /* List Pairings */
        bool first = true;
        for (int i = 0; i < MAX_CONTROLLERS; i++) {
            if (!g_controllers[i].used) continue;
            if (!first) ap2_tlv8_append(buf, HAP_REPLY_CAP, &off, HAP_TLV_SEPARATOR, NULL, 0);
            first = false;
            ap2_tlv8_append(buf, HAP_REPLY_CAP, &off, HAP_TLV_IDENTIFIER, g_controllers[i].id, g_controllers[i].id_len);
            ap2_tlv8_append(buf, HAP_REPLY_CAP, &off, HAP_TLV_PUBLIC_KEY, g_controllers[i].ltpk, AP2_HAP_KEY_LEN);
            ap2_tlv8_append_u8(buf, HAP_REPLY_CAP, &off, HAP_TLV_PERMISSIONS, g_controllers[i].perm);
        }
        LOGI("HAP /pair-list served (%zu bytes)", off);
    }

    pthread_mutex_unlock(&g_lock);
    *out_buf = buf;
    *out_len = off;
    return 1;
}
