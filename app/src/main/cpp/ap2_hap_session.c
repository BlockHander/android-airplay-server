#include "ap2_hap_session.h"

#include <stdlib.h>
#include <string.h>
#include <openssl/crypto.h>

#include "ap2_hap_srp.h"
#include "ap2_hap_tlv8.h"

#define SETUP_USERNAME      "Pair-Setup"
#define TRANSIENT_PASSWORD  "3939"
#define TLV_FLAG_TRANSIENT  0x10U
#define PERM_ADMIN          0x01U

#define KDF_SALT_CONTROL "Control-Salt"
#define KDF_INFO_READ    "Control-Read-Encryption-Key"
#define KDF_INFO_WRITE   "Control-Write-Encryption-Key"

#define MAX_M5_PLAIN (2u * (AP2_HAP_ID_MAX + AP2_HAP_KEY_LEN + AP2_HAP_SIG_LEN) + 32u)
#define MAX_M6_PLAIN (AP2_HAP_ID_MAX + AP2_HAP_KEY_LEN + AP2_HAP_SIG_LEN + 16u)
#define MAX_PV_CIPHER 512u

struct ap2_hap_ctx {
    uint8_t id_seed[AP2_HAP_KEY_LEN];
    uint8_t id_pub[AP2_HAP_KEY_LEN];
    char pairing_id[AP2_HAP_ID_MAX + 1];
    char setup_code[16];
    bool has_admin;
    void *user;
    ap2_hap_store_controller_fn on_store;
    ap2_hap_find_controller_fn on_find;

    /* Pair-Setup */
    ap2_hap_srp_t *srp;
    int setup_state;
    bool setup_transient;

    /* Pair-Verify */
    uint8_t pv_pub[AP2_HAP_KEY_LEN];
    uint8_t pv_priv[AP2_HAP_KEY_LEN];
    uint8_t client_pub[AP2_HAP_KEY_LEN];
    uint8_t verify_key[AP2_HAP_KEY_LEN];
    int verify_state;

    /* Established session keys */
    uint8_t shared_secret[AP2_HAP_KEY_LEN];
    uint8_t encrypt_key[AP2_HAP_KEY_LEN];
    uint8_t decrypt_key[AP2_HAP_KEY_LEN];
    bool established;
    bool controller_verified;
};

static int kdf_str(const char *salt, const char *info,
                   const uint8_t *ikm, size_t ikm_len,
                   uint8_t *out, size_t out_len) {
    return ap2_hap_hkdf_sha512((const uint8_t *)salt, strlen(salt),
                               ikm, ikm_len,
                               (const uint8_t *)info, strlen(info),
                               out, out_len);
}

static int write_error(uint8_t state, uint8_t code,
                       uint8_t *out, size_t cap, size_t *out_len) {
    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, state) != 0 ||
        ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_ERROR, code) != 0) {
        return -1;
    }
    *out_len = off;
    return 0;
}

static int set_control_keys(ap2_hap_ctx_t *ctx, const uint8_t *secret, size_t len) {
    if (kdf_str(KDF_SALT_CONTROL, KDF_INFO_READ, secret, len,
                ctx->encrypt_key, AP2_HAP_KEY_LEN) != 0 ||
        kdf_str(KDF_SALT_CONTROL, KDF_INFO_WRITE, secret, len,
                ctx->decrypt_key, AP2_HAP_KEY_LEN) != 0) {
        return -1;
    }
    return 0;
}

static bool wants_transient(const uint8_t *input, size_t input_len) {
    uint8_t buf[4] = {0};
    size_t len = 0;
    if (ap2_tlv8_find(input, input_len, HAP_TLV_FLAGS, buf, sizeof(buf), &len) != 0) {
        return false;
    }
    uint32_t v = 0;
    for (size_t i = 0; i < len && i < 4; i++) v |= ((uint32_t)buf[i]) << (8u * i);
    return (v & TLV_FLAG_TRANSIENT) != 0;
}

ap2_hap_ctx_t *ap2_hap_ctx_new(const ap2_hap_config_t *cfg) {
    if (!cfg || !cfg->identity_seed || !cfg->pairing_id || !cfg->setup_code) return NULL;
    ap2_hap_ctx_t *ctx = (ap2_hap_ctx_t *)calloc(1, sizeof(ap2_hap_ctx_t));
    if (!ctx) return NULL;
    memcpy(ctx->id_seed, cfg->identity_seed, AP2_HAP_KEY_LEN);
    if (ap2_hap_ed25519_pubkey(ctx->id_seed, ctx->id_pub) != 0) {
        free(ctx);
        return NULL;
    }
    strncpy(ctx->pairing_id, cfg->pairing_id, AP2_HAP_ID_MAX);
    strncpy(ctx->setup_code, cfg->setup_code, sizeof(ctx->setup_code) - 1);
    ctx->has_admin = cfg->has_admin;
    ctx->user = cfg->user;
    ctx->on_store = cfg->on_store;
    ctx->on_find = cfg->on_find;
    return ctx;
}

void ap2_hap_ctx_free(ap2_hap_ctx_t *ctx) {
    if (!ctx) return;
    if (ctx->srp) ap2_hap_srp_free(ctx->srp);
    OPENSSL_cleanse(ctx, sizeof(*ctx));
    free(ctx);
}

static int setup_m1(ap2_hap_ctx_t *ctx, const uint8_t *in, size_t in_len,
                    uint8_t *out, size_t cap, size_t *out_len) {
    bool transient = wants_transient(in, in_len);
    if (!transient && ctx->has_admin) {
        return write_error(2, HAP_ERR_UNAVAILABLE, out, cap, out_len);
    }
    ctx->controller_verified = false;
    ctx->established = false;
    ctx->setup_state = 0;
    if (ctx->srp) ap2_hap_srp_free(ctx->srp);
    ctx->srp = ap2_hap_srp_new();
    if (!ctx->srp) return -1;
    ctx->setup_transient = transient;

    const char *pw = transient ? TRANSIENT_PASSWORD : ctx->setup_code;
    if (ap2_hap_srp_start(ctx->srp, SETUP_USERNAME, pw) != 0) return -1;

    size_t pub_len = 0;
    const uint8_t *pub = ap2_hap_srp_public_key(ctx->srp, &pub_len);
    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, 2) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_SALT, ap2_hap_srp_salt(ctx->srp), AP2_SRP_SALT_BYTES) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_PUBLIC_KEY, pub, pub_len) != 0) {
        return -1;
    }
    *out_len = off;
    ctx->setup_state = 2;
    return 0;
}

static int setup_m3(ap2_hap_ctx_t *ctx, const uint8_t *in, size_t in_len,
                    uint8_t *out, size_t cap, size_t *out_len) {
    if (!ctx->srp || ctx->setup_state != 2) return -1;
    uint8_t client_pub[AP2_SRP_PRIME_BYTES];
    uint8_t proof[AP2_SRP_PROOF_BYTES];
    size_t cpub_len = 0, proof_len = 0;
    if (ap2_tlv8_find(in, in_len, HAP_TLV_PUBLIC_KEY, client_pub, sizeof(client_pub), &cpub_len) != 0 ||
        ap2_tlv8_find(in, in_len, HAP_TLV_PROOF, proof, sizeof(proof), &proof_len) != 0 ||
        cpub_len == 0 || proof_len != AP2_SRP_PROOF_BYTES) {
        return -1;
    }
    if (ap2_hap_srp_verify_client(ctx->srp, client_pub, cpub_len, proof, proof_len) != 0) {
        return write_error(4, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }

    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, 4) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_PROOF, ap2_hap_srp_server_proof(ctx->srp), AP2_SRP_PROOF_BYTES) != 0) {
        return -1;
    }
    *out_len = off;
    ctx->setup_state = 4;

    if (ctx->setup_transient) {
        size_t klen = 0;
        const uint8_t *k = ap2_hap_srp_session_key(ctx->srp, &klen);
        if (set_control_keys(ctx, k, klen) != 0) return -1;
        memcpy(ctx->shared_secret, k, AP2_HAP_KEY_LEN);
        ctx->established = true;
    }
    return 0;
}

static int setup_m5(ap2_hap_ctx_t *ctx, const uint8_t *in, size_t in_len,
                    uint8_t *out, size_t cap, size_t *out_len) {
    if (!ctx->srp || ctx->setup_state != 4 || ctx->setup_transient) return -1;

    uint8_t cipher[MAX_M5_PLAIN + AP2_HAP_TAG_LEN];
    size_t cipher_len = 0;
    if (ap2_tlv8_find(in, in_len, HAP_TLV_ENCRYPTED, cipher, sizeof(cipher), &cipher_len) != 0 ||
        cipher_len < AP2_HAP_TAG_LEN) {
        return write_error(6, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }

    size_t klen = 0;
    const uint8_t *key = ap2_hap_srp_session_key(ctx->srp, &klen);
    uint8_t enc_key[AP2_HAP_KEY_LEN];
    if (kdf_str("Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info",
                key, klen, enc_key, sizeof(enc_key)) != 0) {
        return -1;
    }

    uint8_t plain[MAX_M5_PLAIN];
    if (ap2_hap_aead_open(enc_key, "PS-Msg05", cipher, cipher_len, plain) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return write_error(6, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }
    size_t plain_len = cipher_len - AP2_HAP_TAG_LEN;

    uint8_t cid[AP2_HAP_ID_MAX], cpk[AP2_HAP_KEY_LEN], csig[AP2_HAP_SIG_LEN];
    size_t cid_len = 0, cpk_len = 0, csig_len = 0;
    if (ap2_tlv8_find(plain, plain_len, HAP_TLV_IDENTIFIER, cid, sizeof(cid), &cid_len) != 0 ||
        ap2_tlv8_find(plain, plain_len, HAP_TLV_PUBLIC_KEY, cpk, sizeof(cpk), &cpk_len) != 0 ||
        ap2_tlv8_find(plain, plain_len, HAP_TLV_SIGNATURE, csig, sizeof(csig), &csig_len) != 0 ||
        cpk_len != AP2_HAP_KEY_LEN || csig_len != AP2_HAP_SIG_LEN) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return write_error(6, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }

    uint8_t sign_salt[32];
    uint8_t info[32 + AP2_HAP_ID_MAX + AP2_HAP_KEY_LEN];
    if (kdf_str("Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info",
                key, klen, sign_salt, sizeof(sign_salt)) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return -1;
    }
    memcpy(info, sign_salt, 32);
    memcpy(info + 32, cid, cid_len);
    memcpy(info + 32 + cid_len, cpk, cpk_len);
    if (ap2_hap_ed25519_verify(cpk, info, 32 + cid_len + cpk_len, csig) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return write_error(6, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }

    if (ctx->on_store && ctx->on_store(ctx->user, cid, cid_len, cpk, PERM_ADMIN) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return write_error(6, HAP_ERR_MAX_PEERS, out, cap, out_len);
    }
    ctx->has_admin = true;
    ctx->controller_verified = true;

    /* Sign accessory response (salt | pairing_id | id_pub) */
    size_t pid_len = strlen(ctx->pairing_id);
    if (kdf_str("Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info",
                key, klen, sign_salt, sizeof(sign_salt)) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return -1;
    }
    memcpy(info, sign_salt, 32);
    memcpy(info + 32, ctx->pairing_id, pid_len);
    memcpy(info + 32 + pid_len, ctx->id_pub, AP2_HAP_KEY_LEN);

    uint8_t own_sig[AP2_HAP_SIG_LEN];
    if (ap2_hap_ed25519_sign(ctx->id_seed, info, 32 + pid_len + AP2_HAP_KEY_LEN, own_sig) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return -1;
    }

    uint8_t m6_plain[MAX_M6_PLAIN];
    size_t m6_off = 0;
    if (ap2_tlv8_append(m6_plain, sizeof(m6_plain), &m6_off, HAP_TLV_IDENTIFIER,
                        (const uint8_t *)ctx->pairing_id, pid_len) != 0 ||
        ap2_tlv8_append(m6_plain, sizeof(m6_plain), &m6_off, HAP_TLV_PUBLIC_KEY,
                        ctx->id_pub, AP2_HAP_KEY_LEN) != 0 ||
        ap2_tlv8_append(m6_plain, sizeof(m6_plain), &m6_off, HAP_TLV_SIGNATURE,
                        own_sig, AP2_HAP_SIG_LEN) != 0) {
        OPENSSL_cleanse(enc_key, sizeof(enc_key));
        return -1;
    }

    uint8_t m6_cipher[MAX_M6_PLAIN + AP2_HAP_TAG_LEN];
    int sealed = ap2_hap_aead_seal(enc_key, "PS-Msg06", m6_plain, m6_off, m6_cipher);
    OPENSSL_cleanse(enc_key, sizeof(enc_key));
    if (sealed != 0) return -1;

    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, 6) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_ENCRYPTED, m6_cipher, m6_off + AP2_HAP_TAG_LEN) != 0) {
        return -1;
    }
    *out_len = off;
    ctx->setup_state = 6;
    if (set_control_keys(ctx, key, klen) == 0) {
        memcpy(ctx->shared_secret, key, AP2_HAP_KEY_LEN);
        ctx->established = true;
    }
    return 0;
}

int ap2_hap_handle_pair_setup(ap2_hap_ctx_t *ctx,
                              const uint8_t *input, size_t input_len,
                              uint8_t *output, size_t output_cap, size_t *output_len) {
    if (!ctx || !input || !output || !output_len) return -1;
    uint8_t state = 0;
    if (ap2_tlv8_find_u8(input, input_len, HAP_TLV_STATE, &state) != 0) return -1;
    switch (state) {
        case 1: return setup_m1(ctx, input, input_len, output, output_cap, output_len);
        case 3: return setup_m3(ctx, input, input_len, output, output_cap, output_len);
        case 5: return setup_m5(ctx, input, input_len, output, output_cap, output_len);
        default: return write_error((uint8_t)(state + 1), HAP_ERR_UNKNOWN, output, output_cap, output_len);
    }
}

static int verify_m1(ap2_hap_ctx_t *ctx, const uint8_t *in, size_t in_len,
                     uint8_t *out, size_t cap, size_t *out_len) {
    uint8_t cpub[AP2_HAP_KEY_LEN];
    size_t cpub_len = 0;
    if (ap2_tlv8_find(in, in_len, HAP_TLV_PUBLIC_KEY, cpub, sizeof(cpub), &cpub_len) != 0 ||
        cpub_len != AP2_HAP_KEY_LEN) {
        return -1;
    }
    ctx->controller_verified = false;
    ctx->established = false;
    ctx->verify_state = 0;
    memcpy(ctx->client_pub, cpub, AP2_HAP_KEY_LEN);
    if (ap2_hap_x25519_keypair(ctx->pv_priv, ctx->pv_pub) != 0 ||
        ap2_hap_x25519_shared(ctx->pv_priv, ctx->client_pub, ctx->shared_secret) != 0) {
        return -1;
    }

    size_t pid_len = strlen(ctx->pairing_id);
    uint8_t msg[2 * AP2_HAP_KEY_LEN + AP2_HAP_ID_MAX];
    memcpy(msg, ctx->pv_pub, AP2_HAP_KEY_LEN);
    memcpy(msg + AP2_HAP_KEY_LEN, ctx->pairing_id, pid_len);
    memcpy(msg + AP2_HAP_KEY_LEN + pid_len, ctx->client_pub, AP2_HAP_KEY_LEN);

    uint8_t sig[AP2_HAP_SIG_LEN];
    if (ap2_hap_ed25519_sign(ctx->id_seed, msg, 2 * AP2_HAP_KEY_LEN + pid_len, sig) != 0) {
        return -1;
    }

    uint8_t inner[AP2_HAP_ID_MAX + AP2_HAP_SIG_LEN + 16];
    size_t inner_off = 0;
    if (ap2_tlv8_append(inner, sizeof(inner), &inner_off, HAP_TLV_IDENTIFIER,
                        (const uint8_t *)ctx->pairing_id, pid_len) != 0 ||
        ap2_tlv8_append(inner, sizeof(inner), &inner_off, HAP_TLV_SIGNATURE,
                        sig, AP2_HAP_SIG_LEN) != 0) {
        return -1;
    }

    if (kdf_str("Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info",
                ctx->shared_secret, AP2_HAP_KEY_LEN,
                ctx->verify_key, AP2_HAP_KEY_LEN) != 0) {
        return -1;
    }
    uint8_t cipher[sizeof(inner) + AP2_HAP_TAG_LEN];
    if (ap2_hap_aead_seal(ctx->verify_key, "PV-Msg02", inner, inner_off, cipher) != 0) {
        return -1;
    }

    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, 2) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_PUBLIC_KEY, ctx->pv_pub, AP2_HAP_KEY_LEN) != 0 ||
        ap2_tlv8_append(out, cap, &off, HAP_TLV_ENCRYPTED, cipher, inner_off + AP2_HAP_TAG_LEN) != 0) {
        return -1;
    }
    *out_len = off;
    ctx->verify_state = 2;
    return 0;
}

static int verify_m3(ap2_hap_ctx_t *ctx, const uint8_t *in, size_t in_len,
                     uint8_t *out, size_t cap, size_t *out_len) {
    uint8_t cipher[MAX_PV_CIPHER], plain[MAX_PV_CIPHER];
    size_t cipher_len = 0;
    if (ctx->verify_state != 2 ||
        ap2_tlv8_find(in, in_len, HAP_TLV_ENCRYPTED, cipher, sizeof(cipher), &cipher_len) != 0 ||
        cipher_len < AP2_HAP_TAG_LEN ||
        ap2_hap_aead_open(ctx->verify_key, "PV-Msg03", cipher, cipher_len, plain) != 0) {
        return write_error(4, HAP_ERR_AUTHENTICATION, out, cap, out_len);
    }

    size_t plain_len = cipher_len - AP2_HAP_TAG_LEN;
    uint8_t cid[AP2_HAP_ID_MAX], csig[AP2_HAP_SIG_LEN], ltpk[AP2_HAP_KEY_LEN];
    size_t cid_len = 0, csig_len = 0;
    uint8_t perm = 0;
    if (ctx->on_find &&
        ap2_tlv8_find(plain, plain_len, HAP_TLV_IDENTIFIER, cid, sizeof(cid), &cid_len) == 0 &&
        cid_len > 0 &&
        ctx->on_find(ctx->user, cid, cid_len, ltpk, &perm)) {
        if (ap2_tlv8_find(plain, plain_len, HAP_TLV_SIGNATURE, csig, sizeof(csig), &csig_len) != 0 ||
            csig_len != AP2_HAP_SIG_LEN) {
            return write_error(4, HAP_ERR_AUTHENTICATION, out, cap, out_len);
        }
        uint8_t msg[2 * AP2_HAP_KEY_LEN + AP2_HAP_ID_MAX];
        memcpy(msg, ctx->client_pub, AP2_HAP_KEY_LEN);
        memcpy(msg + AP2_HAP_KEY_LEN, cid, cid_len);
        memcpy(msg + AP2_HAP_KEY_LEN + cid_len, ctx->pv_pub, AP2_HAP_KEY_LEN);
        if (ap2_hap_ed25519_verify(ltpk, msg, 2 * AP2_HAP_KEY_LEN + cid_len, csig) != 0) {
            return write_error(4, HAP_ERR_AUTHENTICATION, out, cap, out_len);
        }
        ctx->controller_verified = true;
    }

    if (set_control_keys(ctx, ctx->shared_secret, AP2_HAP_KEY_LEN) != 0) return -1;
    ctx->established = true;
    ctx->verify_state = 4;

    size_t off = 0;
    if (ap2_tlv8_append_u8(out, cap, &off, HAP_TLV_STATE, 4) != 0) return -1;
    *out_len = off;
    return 0;
}

int ap2_hap_handle_pair_verify(ap2_hap_ctx_t *ctx,
                               const uint8_t *input, size_t input_len,
                               uint8_t *output, size_t output_cap, size_t *output_len) {
    if (!ctx || !input || !output || !output_len) return -1;
    uint8_t state = 0;
    if (ap2_tlv8_find_u8(input, input_len, HAP_TLV_STATE, &state) != 0) return -1;
    switch (state) {
        case 1: return verify_m1(ctx, input, input_len, output, output_cap, output_len);
        case 3: return verify_m3(ctx, input, input_len, output, output_cap, output_len);
        default: return write_error((uint8_t)(state + 1), HAP_ERR_UNKNOWN, output, output_cap, output_len);
    }
}

bool ap2_hap_ctx_established(const ap2_hap_ctx_t *ctx) { return ctx && ctx->established; }
bool ap2_hap_ctx_controller_verified(const ap2_hap_ctx_t *ctx) { return ctx && ctx->controller_verified; }
const uint8_t *ap2_hap_ctx_encrypt_key(const ap2_hap_ctx_t *ctx) { return ctx ? ctx->encrypt_key : NULL; }
const uint8_t *ap2_hap_ctx_decrypt_key(const ap2_hap_ctx_t *ctx) { return ctx ? ctx->decrypt_key : NULL; }
