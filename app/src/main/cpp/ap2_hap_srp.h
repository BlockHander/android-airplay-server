#ifndef AP2_HAP_SRP_H
#define AP2_HAP_SRP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP2_SRP_SALT_BYTES        16
#define AP2_SRP_PRIME_BYTES       384  /* RFC 5054 3072-bit group */
#define AP2_SRP_PROOF_BYTES       64   /* SHA-512 */
#define AP2_SRP_SESSION_KEY_BYTES 64   /* SHA-512 */

typedef struct ap2_hap_srp ap2_hap_srp_t;

ap2_hap_srp_t *ap2_hap_srp_new(void);
void ap2_hap_srp_free(ap2_hap_srp_t *srp);

/* Start a server-side SRP-6a handshake for username ("Pair-Setup") and password (PIN).
 * Returns 0 on success, -1 on error. */
int ap2_hap_srp_start(ap2_hap_srp_t *srp, const char *username, const char *password);

const uint8_t *ap2_hap_srp_salt(const ap2_hap_srp_t *srp);
const uint8_t *ap2_hap_srp_public_key(const ap2_hap_srp_t *srp, size_t *out_len);

/* Verify client public key A and proof M1; computes session key K and server proof M2.
 * Returns 0 if valid, -1 if rejected. */
int ap2_hap_srp_verify_client(ap2_hap_srp_t *srp,
                              const uint8_t *client_pub, size_t client_pub_len,
                              const uint8_t *client_proof, size_t client_proof_len);

const uint8_t *ap2_hap_srp_server_proof(const ap2_hap_srp_t *srp);
const uint8_t *ap2_hap_srp_session_key(const ap2_hap_srp_t *srp, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_HAP_SRP_H */
