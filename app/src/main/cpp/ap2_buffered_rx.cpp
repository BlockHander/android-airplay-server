#include "ap2_buffered_rx.h"

#include <android/log.h>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "ap2_hap_crypto.h"
#include "audio_engine.h"
#include "audio_time.h"

#define TAG "AirPlayAP2Rx"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

namespace {

constexpr size_t kRtpHeaderLen = 12;
constexpr size_t kRtpAadOffset = 4;
constexpr size_t kRtpAadLen = 8;
constexpr size_t kNonceTailLen = 8;
constexpr size_t kMaxPacketLen = 65536;

std::mutex g_mutex;
std::thread g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_reanchor{false};
std::atomic<uint32_t> g_flush_gen{0};
bool g_flush_has_seq = false;
bool g_flush_has_ts = false;
uint32_t g_flush_until_seq = 0;
uint32_t g_flush_until_ts = 0;
AudioEngine *g_engine = nullptr;
int g_listen_fd = -1;
int g_client_fd = -1;

int recv_exact(int fd, uint8_t *dst, size_t len) {
    size_t got = 0;
    while (got < len && g_running.load(std::memory_order_acquire)) {
        ssize_t r = recv(fd, dst + got, len - got, 0);
        if (r == 0) return 0;
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        got += static_cast<size_t>(r);
    }
    return got == len ? 1 : 0;
}

inline uint32_t read_be32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

void rx_thread_main(AudioEngine *engine, int listen_fd,
                    bool has_key, std::vector<uint8_t> key,
                    int ct, int spf, int sample_rate) {
    LOGI("AP2 type 103 listener started (ct=%d, spf=%d, sr=%d, encrypted=%d)",
         ct, spf, sample_rate, has_key ? 1 : 0);

    struct sockaddr_storage addr{};
    socklen_t addr_len = sizeof(addr);
    int cfd = accept(listen_fd, reinterpret_cast<struct sockaddr *>(&addr), &addr_len);
    if (cfd < 0 || !g_running.load(std::memory_order_acquire)) {
        if (cfd >= 0) close(cfd);
        LOGI("AP2 type 103 accept exited");
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_client_fd = cfd;
    }

    LOGI("AP2 type 103 client connected (fd=%d)", cfd);

    audio_engine_set_sample_rate(engine, sample_rate);
    audio_engine_on_format(engine, ct, spf);
    audio_engine_start(engine);

    std::vector<uint8_t> pkt(kMaxPacketLen);
    std::vector<uint8_t> plain(kMaxPacketLen);

    bool anchored = false;
    uint32_t base_ts = 0;
    int64_t base_ns = 0;
    uint32_t seen_flush_gen = g_flush_gen.load(std::memory_order_acquire);
    bool drop_until_target = false;
    bool drop_has_seq = false;
    bool drop_has_ts = false;
    uint32_t drop_until_seq = 0;
    uint32_t drop_until_ts = 0;
    bool engine_playing = true;
    uint64_t pkt_count = 0;
    uint64_t dec_errors = 0;

    auto sync_flush = [&]() {
        uint32_t gen = g_flush_gen.load(std::memory_order_acquire);
        if (gen != seen_flush_gen) {
            seen_flush_gen = gen;
            std::lock_guard<std::mutex> lk(g_mutex);
            drop_has_seq = g_flush_has_seq;
            drop_has_ts = g_flush_has_ts;
            drop_until_seq = g_flush_until_seq;
            drop_until_ts = g_flush_until_ts;
            drop_until_target = (drop_has_seq || drop_has_ts);
            anchored = false;
            engine_playing = false;
        }
        if (g_reanchor.exchange(false, std::memory_order_acq_rel)) {
            anchored = false;
        }
    };

    while (g_running.load(std::memory_order_acquire)) {
        uint8_t len_hdr[2];
        if (recv_exact(cfd, len_hdr, 2) <= 0) break;

        uint16_t total_len = static_cast<uint16_t>((len_hdr[0] << 8) | len_hdr[1]);
        if (total_len <= 2 + kRtpHeaderLen) continue;
        size_t pkt_len = static_cast<size_t>(total_len - 2);
        if (pkt_len > pkt.size()) pkt.resize(pkt_len);

        if (recv_exact(cfd, pkt.data(), pkt_len) <= 0) break;

        uint16_t rtp_seq = static_cast<uint16_t>((pkt[2] << 8) | pkt[3]);
        uint32_t rtp_ts = read_be32(pkt.data() + 4);
        const uint8_t *payload = pkt.data() + kRtpHeaderLen;
        size_t payload_len = pkt_len - kRtpHeaderLen;

        sync_flush();
        if (drop_until_target) {
            bool skip = false;
            if (drop_has_seq &&
                static_cast<int16_t>(rtp_seq - static_cast<uint16_t>(drop_until_seq & 0xFFFFu)) < 0) {
                skip = true;
            } else if (!drop_has_seq && drop_has_ts &&
                       static_cast<int32_t>(rtp_ts - drop_until_ts) < 0) {
                skip = true;
            }
            if (skip) continue;
            drop_until_target = false;
            anchored = false;
        }

        const uint8_t *out_ptr = payload;
        size_t out_len = payload_len;

        if (has_key) {
            if (payload_len < AP2_HAP_TAG_LEN + kNonceTailLen) {
                dec_errors++;
                continue;
            }
            size_t sealed_len = payload_len - kNonceTailLen;
            size_t body_len = sealed_len - AP2_HAP_TAG_LEN;
            uint8_t nonce[AP2_HAP_NONCE_LEN] = {};
            memcpy(nonce + AP2_HAP_NONCE_LEN - kNonceTailLen, payload + sealed_len, kNonceTailLen);

            if (body_len > plain.size()) plain.resize(body_len);
            if (ap2_hap_aead_open_aad(key.data(), nonce,
                                      pkt.data() + kRtpAadOffset, kRtpAadLen,
                                      payload, body_len,
                                      payload + body_len,
                                      plain.data()) != 0) {
                dec_errors++;
                if (dec_errors <= 5) {
                    LOGW("AP2 type 103 decrypt failed (#%llu, pkt_len=%zu)",
                         static_cast<unsigned long long>(dec_errors), pkt_len);
                }
                continue;
            }
            out_ptr = plain.data();
            out_len = body_len;
        }

        /* Hold packet while explicitly paused (SETRATEANCHORTIME rate=0). */
        while (g_paused.load(std::memory_order_acquire) &&
               g_running.load(std::memory_order_acquire)) {
            sync_flush();
            if (drop_until_target) break;
            usleep(10'000);
        }
        if (!g_running.load(std::memory_order_acquire)) break;
        if (drop_until_target) continue;

        if (!anchored) {
            anchored = true;
            base_ts = rtp_ts;
            base_ns = monoNs();
        }
        int32_t delta_samples = static_cast<int32_t>(rtp_ts - base_ts);
        int64_t pts_ns = base_ns + (static_cast<int64_t>(delta_samples) * 1'000'000'000LL) / sample_rate;

        /* Pace buffered TCP bursts so TimelineBuffer stays ~80 ms ahead of real time
         * instead of overflowing its jitter histogram with multi-second bursts. */
        constexpr int64_t kMaxLeadNs = 80'000'000LL;
        int64_t wait_ns = pts_ns - monoNs() - kMaxLeadNs;
        bool aborted_wait = false;
        while (wait_ns > 0 && g_running.load(std::memory_order_acquire)) {
            if (g_paused.load(std::memory_order_acquire) ||
                g_flush_gen.load(std::memory_order_acquire) != seen_flush_gen) {
                aborted_wait = true;
                break;
            }
            int64_t sleep_us = std::min<int64_t>(wait_ns / 1000, 10'000);
            if (sleep_us > 0) usleep(static_cast<useconds_t>(sleep_us));
            wait_ns = pts_ns - monoNs() - kMaxLeadNs;
        }
        if (aborted_wait) {
            sync_flush();
            continue;
        }

        if (!engine_playing) {
            audio_engine_start(engine);
            engine_playing = true;
        }

        if (out_len > 0) {
            audio_engine_decode(engine, out_ptr, static_cast<int>(out_len), ct, pts_ns);
            pkt_count++;
            if (pkt_count == 1 || (pkt_count % 200) == 0) {
                LOGI("AP2 type 103 rx: packets=%llu errors=%llu len=%zu",
                     static_cast<unsigned long long>(pkt_count),
                     static_cast<unsigned long long>(dec_errors),
                     out_len);
            }
        }
    }

    audio_engine_pause(engine);
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        if (g_client_fd == cfd) g_client_fd = -1;
    }
    close(cfd);
    LOGI("AP2 type 103 stream ended (packets=%llu, errors=%llu)",
         static_cast<unsigned long long>(pkt_count),
         static_cast<unsigned long long>(dec_errors));
}

}  // namespace

extern "C" {

int ap2_buffered_rx_start(AudioEngine *engine,
                          const uint8_t *shk, size_t shk_len,
                          int ct, int spf, int sample_rate,
                          uint16_t *out_port) {
    if (!engine || !out_port) return -1;
    ap2_buffered_rx_stop();

    int fd = socket(AF_INET6, SOCK_STREAM, 0);
    int opt = 1;
    if (fd >= 0) {
        int v6only = 0;
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only));
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        struct sockaddr_in6 addr{};
        addr.sin6_family = AF_INET6;
        addr.sin6_addr = in6addr_any;
        addr.sin6_port = 0;
        if (bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
            listen(fd, 1) != 0) {
            close(fd);
            fd = -1;
        }
    }
    if (fd < 0) {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = 0;
        if (bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
            listen(fd, 1) != 0) {
            close(fd);
            return -1;
        }
    }

    struct sockaddr_storage bound{};
    socklen_t blen = sizeof(bound);
    if (getsockname(fd, reinterpret_cast<struct sockaddr *>(&bound), &blen) != 0) {
        close(fd);
        return -1;
    }
    uint16_t port = (bound.ss_family == AF_INET6)
        ? ntohs(reinterpret_cast<struct sockaddr_in6 *>(&bound)->sin6_port)
        : ntohs(reinterpret_cast<struct sockaddr_in *>(&bound)->sin_port);

    bool has_key = (shk != nullptr && shk_len == AP2_HAP_KEY_LEN);
    std::vector<uint8_t> key_vec;
    if (has_key) key_vec.assign(shk, shk + shk_len);

    int use_ct = (ct == 2 || ct == 4 || ct == 8) ? ct : 4;
    int use_spf = (spf > 0) ? spf : (use_ct == 2 ? 352 : 1024);
    int use_sr = (sample_rate == 48000) ? 48000 : 44100;

    std::lock_guard<std::mutex> lk(g_mutex);
    g_engine = engine;
    g_paused.store(false, std::memory_order_release);
    g_reanchor.store(false, std::memory_order_release);
    g_flush_has_seq = false;
    g_flush_has_ts = false;
    g_listen_fd = fd;
    g_running.store(true, std::memory_order_release);
    g_thread = std::thread(rx_thread_main, engine, fd, has_key, std::move(key_vec),
                           use_ct, use_spf, use_sr);
    *out_port = port;
    LOGI("AP2 type 103 TCP dataPort=%u bound", port);
    return 0;
}

void ap2_buffered_rx_stop(void) {
    g_running.store(false, std::memory_order_release);
    g_paused.store(false, std::memory_order_release);
    int lfd = -1, cfd = -1;
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        lfd = g_listen_fd; g_listen_fd = -1;
        cfd = g_client_fd; g_client_fd = -1;
        if (g_thread.joinable()) to_join = std::move(g_thread);
    }
    if (lfd >= 0) { shutdown(lfd, SHUT_RDWR); close(lfd); }
    if (cfd >= 0) { shutdown(cfd, SHUT_RDWR); close(cfd); }
    if (to_join.joinable()) to_join.join();
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_engine = nullptr;
    }
}

void ap2_buffered_rx_set_rate(int playing) {
    AudioEngine *eng = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        eng = g_engine;
    }
    if (!playing) {
        g_paused.store(true, std::memory_order_release);
        if (eng) audio_engine_pause(eng);
        LOGI("AP2 type 103 rate=0 -> paused");
    } else {
        g_reanchor.store(true, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        if (eng) audio_engine_start(eng);
        LOGI("AP2 type 103 rate=1 -> resumed");
    }
}

void ap2_buffered_rx_flush(int has_until_seq, uint32_t until_seq,
                           int has_until_ts, uint32_t until_ts) {
    AudioEngine *eng = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        eng = g_engine;
        g_flush_has_seq = (has_until_seq != 0);
        g_flush_has_ts = (has_until_ts != 0);
        g_flush_until_seq = until_seq;
        g_flush_until_ts = until_ts;
    }
    g_flush_gen.fetch_add(1, std::memory_order_acq_rel);
    if (eng) audio_engine_pause(eng);
    LOGI("AP2 type 103 flush (hasSeq=%d seq=%u hasTs=%d ts=%u)",
         has_until_seq, until_seq, has_until_ts, until_ts);
}

}  // extern "C"
