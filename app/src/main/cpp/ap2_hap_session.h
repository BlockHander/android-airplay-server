#ifndef AP2_HAP_SESSION_H
#define AP2_HAP_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ap2_hap_crypto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AP2_HAP_ID_MAX 64

typedef struct ap2_hap_ctx ap2_hap_ctx_t;

/* Callback invoked when full pair-setup M5 verifies a new admin controller. */
typedef int (*ap2_hap_store_controller_fn)(void *user,
                                           const uint8_t *id, size_t id_len,
                                           const uint8_t ltpk[AP2_HAP_KEY_LEN],
                                           uint8_t permissions);

/* Callback invoked during pair-verify M3 to look up a stored controller LTPK. */
typedef bool (*ap2_hap_find_controller_fn)(void *user,
                                           const uint8_t *id, size_t id_len,
                                           uint8_t ltpk_out[AP2_HAP_KEY_LEN],
                                           uint8_t *perm_out);

typedef struct {
    const uint8_t *identity_seed;  /* 32-byte Ed25519 seed */
    const char *pairing_id;        /* Advertised "pi" UUID / MAC string */
    const char *setup_code;        /* 8-digit HomeKit setup code (e.g. "031-45-154") */
    bool has_admin;
    void *user;
    ap2_hap_store_controller_fn on_store;
    ap2_hap_find_controller_fn on_find;
} ap2_hap_config_t;

ap2_hap_ctx_t *ap2_hap_ctx_new(const ap2_hap_config_t *cfg);
void ap2_hap_ctx_free(ap2_hap_ctx_t *ctx);

/* Dispatch /pair-setup TLV8 message (M1, M3, M5). Returns 0 on success. */
int ap2_hap_handle_pair_setup(ap2_hap_ctx_t *ctx,
                              const uint8_t *input, size_t input_len,
                              uint8_t *output, size_t output_cap, size_t *output_len);

/* Dispatch /pair-verify TLV8 message (M1, M3). Returns 0 on success. */
int ap2_hap_handle_pair_verify(ap2_hap_ctx_t *ctx,
                               const uint8_t *input, size_t input_len,
                               uint8_t *output, size_t output_cap, size_t *output_len);

bool ap2_hap_ctx_established(const ap2_hap_ctx_t *ctx);
bool ap2_hap_ctx_controller_verified(const ap2_hap_ctx_t *ctx);
const uint8_t *ap2_hap_ctx_encrypt_key(const ap2_hap_ctx_t *ctx);
const uint8_t *ap2_hap_ctx_decrypt_key(const ap2_hap_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_HAP_SESSION_H */
