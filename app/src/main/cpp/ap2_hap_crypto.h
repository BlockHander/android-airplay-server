#ifndef AP2_HAP_CRYPTO_H
#define AP2_HAP_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP2_HAP_KEY_LEN   32
#define AP2_HAP_SIG_LEN   64
#define AP2_HAP_TAG_LEN   16
#define AP2_HAP_NONCE_LEN 12

/* RFC 5869 HKDF-SHA512. Returns 0 on success, -1 on error. */
int ap2_hap_hkdf_sha512(const uint8_t *salt, size_t salt_len,
                        const uint8_t *ikm, size_t ikm_len,
                        const uint8_t *info, size_t info_len,
                        uint8_t *okm, size_t okm_len);

/* ChaCha20-Poly1305 IETF AEAD with HAP 8-byte label nonce (bytes 0..3 = 0, 4..11 = label).
 * cipher buffer must hold plain_len + AP2_HAP_TAG_LEN bytes. Returns 0 on success. */
int ap2_hap_aead_seal(const uint8_t key[AP2_HAP_KEY_LEN], const char label[8],
                      const uint8_t *plain, size_t plain_len,
                      uint8_t *cipher);

/* cipher_len includes the 16-byte Poly1305 tag; plain must hold cipher_len - 16 bytes. */
int ap2_hap_aead_open(const uint8_t key[AP2_HAP_KEY_LEN], const char label[8],
                      const uint8_t *cipher, size_t cipher_len,
                      uint8_t *plain);

/* ChaCha20-Poly1305 IETF AEAD with explicit 12-byte nonce and AAD (for HAP RTSP frames). */
int ap2_hap_aead_seal_aad(const uint8_t key[AP2_HAP_KEY_LEN],
                          const uint8_t nonce[AP2_HAP_NONCE_LEN],
                          const uint8_t *aad, size_t aad_len,
                          const uint8_t *plain, size_t plain_len,
                          uint8_t *cipher, uint8_t tag[AP2_HAP_TAG_LEN]);

int ap2_hap_aead_open_aad(const uint8_t key[AP2_HAP_KEY_LEN],
                          const uint8_t nonce[AP2_HAP_NONCE_LEN],
                          const uint8_t *aad, size_t aad_len,
                          const uint8_t *cipher, size_t cipher_len,
                          const uint8_t tag[AP2_HAP_TAG_LEN],
                          uint8_t *plain);

/* Derive Ed25519 public key from a 32-byte private seed. Returns 0 on success. */
int ap2_hap_ed25519_pubkey(const uint8_t seed[AP2_HAP_KEY_LEN],
                           uint8_t pub_out[AP2_HAP_KEY_LEN]);

/* Sign message using a 32-byte Ed25519 seed. Returns 0 on success. */
int ap2_hap_ed25519_sign(const uint8_t seed[AP2_HAP_KEY_LEN],
                         const uint8_t *msg, size_t msg_len,
                         uint8_t sig_out[AP2_HAP_SIG_LEN]);

/* Verify an Ed25519 signature. Returns 0 if valid, -1 otherwise. */
int ap2_hap_ed25519_verify(const uint8_t pub[AP2_HAP_KEY_LEN],
                           const uint8_t *msg, size_t msg_len,
                           const uint8_t sig[AP2_HAP_SIG_LEN]);

/* Generate an ephemeral X25519 keypair (raw 32-byte priv/pub). Returns 0 on success. */
int ap2_hap_x25519_keypair(uint8_t priv_out[AP2_HAP_KEY_LEN],
                           uint8_t pub_out[AP2_HAP_KEY_LEN]);

/* Compute X25519 Diffie-Hellman shared secret. Returns 0 on success. */
int ap2_hap_x25519_shared(const uint8_t priv[AP2_HAP_KEY_LEN],
                          const uint8_t peer_pub[AP2_HAP_KEY_LEN],
                          uint8_t secret_out[AP2_HAP_KEY_LEN]);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_HAP_CRYPTO_H */
