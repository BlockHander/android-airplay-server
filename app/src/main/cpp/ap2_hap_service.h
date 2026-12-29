#ifndef AP2_HAP_SERVICE_H
#define AP2_HAP_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Configure the process-wide HAP pairing service (thread-safe). */
void ap2_hap_service_configure(bool enabled,
                               const uint8_t *identity_seed, size_t seed_len,
                               const char *pairing_id,
                               const char *setup_code,
                               const char *device_name,
                               const char *device_id,
                               const char *manufacturer,
                               const char *serial,
                               const char *firmware,
                               bool has_admin);

bool ap2_hap_service_enabled(void);
bool ap2_hap_service_has_admin(void);
void ap2_hap_service_set_storage_path(const char *path);
void ap2_hap_service_clear_controllers(void);

/* Writes 64 lowercase hex chars + NUL of the accessory Ed25519 public key. Returns 1 if available. */
int ap2_hap_service_get_pk_hex(char out[65]);

/* Track which socket_fd is currently executing an HTTP/RTSP handler on this thread. */
void ap2_hap_service_set_current_fd(int fd);

/* Drop-in recv/send wrappers for httpd.c supporting transparent HAP ChaCha20-Poly1305 framing. */
int ap2_hap_service_recv(int fd, void *buf, size_t cap);
int ap2_hap_service_send(int fd, const void *buf, size_t len);
void ap2_hap_service_close_fd(int fd);

/* Intercept AirPlay 2 RTSP methods unknown to llhttp (SETPEERS, FLUSHBUFFERED,
 * SETRATEANCHORTIME, LOUDNESSNORMALIZATION). Returns 1 if handled (reply sent), 0 otherwise. */
int ap2_hap_service_intercept_ap2(int fd, const uint8_t *buf, size_t len);

struct AudioEngine;
void ap2_hap_service_set_audio_engine(struct AudioEngine *engine);
int ap2_hap_service_handle_setup_103(const uint8_t *shk, size_t shk_len,
                                     int ct, int spf, int sample_rate,
                                     uint16_t *out_data_port,
                                     uint32_t *out_buf_size);

/* Route handlers (return 1 = handled with calloc'd *out_buf, 0 = HAP disabled, -1 = error). */
int ap2_hap_service_handle_pair_setup(const uint8_t *in, size_t in_len,
                                      uint8_t **out_buf, size_t *out_len);
int ap2_hap_service_handle_pair_verify(const uint8_t *in, size_t in_len,
                                       uint8_t **out_buf, size_t *out_len);
int ap2_hap_service_handle_info(uint8_t **out_buf, size_t *out_len);
int ap2_hap_service_handle_configure(const uint8_t *in, size_t in_len,
                                     uint8_t **out_buf, size_t *out_len);
int ap2_hap_service_handle_pairings(const char *url,
                                    const uint8_t *in, size_t in_len,
                                    uint8_t **out_buf, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_HAP_SERVICE_H */
