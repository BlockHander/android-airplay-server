#include "ap2_hap_srp.h"

#include <stdlib.h>
#include <string.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#define SRP_EPHEMERAL_BYTES 32
#define SRP_GENERATOR       5
#define SRP_HASH_BYTES      64

/* RFC 5054 appendix A, 3072-bit group prime N. */
static const uint8_t kGroupPrime[AP2_SRP_PRIME_BYTES] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xC9, 0x0F, 0xDA, 0xA2,
    0x21, 0x68, 0xC2, 0x34, 0xC4, 0xC6, 0x62, 0x8B, 0x80, 0xDC, 0x1C, 0xD1,
    0x29, 0x02, 0x4E, 0x08, 0x8A, 0x67, 0xCC, 0x74, 0x02, 0x0B, 0xBE, 0xA6,
    0x3B, 0x13, 0x9B, 0x22, 0x51, 0x4A, 0x08, 0x79, 0x8E, 0x34, 0x04, 0xDD,
    0xEF, 0x95, 0x19, 0xB3, 0xCD, 0x3A, 0x43, 0x1B, 0x30, 0x2B, 0x0A, 0x6D,
    0xF2, 0x5F, 0x14, 0x37, 0x4F, 0xE1, 0x35, 0x6D, 0x6D, 0x51, 0xC2, 0x45,
    0xE4, 0x85, 0xB5, 0x76, 0x62, 0x5E, 0x7E, 0xC6, 0xF4, 0x4C, 0x42, 0xE9,
    0xA6, 0x37, 0xED, 0x6B, 0x0B, 0xFF, 0x5C, 0xB6, 0xF4, 0x06, 0xB7, 0xED,
    0xEE, 0x38, 0x6B, 0xFB, 0x5A, 0x89, 0x9F, 0xA5, 0xAE, 0x9F, 0x24, 0x11,
    0x7C, 0x4B, 0x1F, 0xE6, 0x49, 0x28, 0x66, 0x51, 0xEC, 0xE4, 0x5B, 0x3D,
    0xC2, 0x00, 0x7C, 0xB8, 0xA1, 0x63, 0xBF, 0x05, 0x98, 0xDA, 0x48, 0x36,
    0x1C, 0x55, 0xD3, 0x9A, 0x69, 0x16, 0x3F, 0xA8, 0xFD, 0x24, 0xCF, 0x5F,
    0x83, 0x65, 0x5D, 0x23, 0xDC, 0xA3, 0xAD, 0x96, 0x1C, 0x62, 0xF3, 0x56,
    0x20, 0x85, 0x52, 0xBB, 0x9E, 0xD5, 0x29, 0x07, 0x70, 0x96, 0x96, 0x6D,
    0x67, 0x0C, 0x35, 0x4E, 0x4A, 0xBC, 0x98, 0x04, 0xF1, 0x74, 0x6C, 0x08,
    0xCA, 0x18, 0x21, 0x7C, 0x32, 0x90, 0x5E, 0x46, 0x2E, 0x36, 0xCE, 0x3B,
    0xE3, 0x9E, 0x77, 0x2C, 0x18, 0x0E, 0x86, 0x03, 0x9B, 0x27, 0x83, 0xA2,
    0xEC, 0x07, 0xA2, 0x8F, 0xB5, 0xC5, 0x5D, 0xF0, 0x6F, 0x4C, 0x52, 0xC9,
    0xDE, 0x2B, 0xCB, 0xF6, 0x95, 0x58, 0x17, 0x18, 0x39, 0x95, 0x49, 0x7C,
    0xEA, 0x95, 0x6A, 0xE5, 0x15, 0xD2, 0x26, 0x18, 0x98, 0xFA, 0x05, 0x10,
    0x15, 0x72, 0x8E, 0x5A, 0x8A, 0xAA, 0xC4, 0x2D, 0xAD, 0x33, 0x17, 0x0D,
    0x04, 0x50, 0x7A, 0x33, 0xA8, 0x55, 0x21, 0xAB, 0xDF, 0x1C, 0xBA, 0x64,
    0xEC, 0xFB, 0x85, 0x04, 0x58, 0xDB, 0xEF, 0x0A, 0x8A, 0xEA, 0x71, 0x57,
    0x5D, 0x06, 0x0C, 0x7D, 0xB3, 0x97, 0x0F, 0x85, 0xA6, 0xE1, 0xE4, 0xC7,
    0xAB, 0xF5, 0xAE, 0x8C, 0xDB, 0x09, 0x33, 0xD7, 0x1E, 0x8C, 0x94, 0xE0,
    0x4A, 0x25, 0x61, 0x9D, 0xCE, 0xE3, 0xD2, 0x26, 0x1A, 0xD2, 0xEE, 0x6B,
    0xF1, 0x2F, 0xFA, 0x06, 0xD9, 0x8A, 0x08, 0x64, 0xD8, 0x76, 0x02, 0x73,
    0x3E, 0xC8, 0x6A, 0x64, 0x52, 0x1F, 0x2B, 0x18, 0x17, 0x7B, 0x20, 0x0C,
    0xBB, 0xE1, 0x17, 0x57, 0x7A, 0x61, 0x5D, 0x6C, 0x77, 0x09, 0x88, 0xC0,
    0xBA, 0xD9, 0x46, 0xE2, 0x08, 0xE2, 0x4F, 0xA0, 0x74, 0xE5, 0xAB, 0x31,
    0x43, 0xDB, 0x5B, 0xFC, 0xE0, 0xFD, 0x10, 0x8E, 0x4B, 0x82, 0xD1, 0x20,
    0xA9, 0x3A, 0xD2, 0xCA, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

struct ap2_hap_srp {
    uint8_t salt[AP2_SRP_SALT_BYTES];
    uint8_t ephemeral[SRP_EPHEMERAL_BYTES];
    uint8_t verifier[AP2_SRP_PRIME_BYTES];
    uint8_t pub_b[AP2_SRP_PRIME_BYTES];
    uint8_t pub_a[AP2_SRP_PRIME_BYTES];
    uint8_t premaster[AP2_SRP_PRIME_BYTES];
    uint8_t user_hash[SRP_HASH_BYTES];
    uint8_t session_key[AP2_SRP_SESSION_KEY_BYTES];
    uint8_t server_proof[AP2_SRP_PROOF_BYTES];
    int started;
    int verified;
};

static int sha512_bytes(const void *data, size_t len, uint8_t out[SRP_HASH_BYTES]) {
    unsigned int out_len = 0;
    return (EVP_Digest(data, len, out, &out_len, EVP_sha512(), NULL) == 1 && out_len == SRP_HASH_BYTES) ? 0 : -1;
}

static int sha512_parts(uint8_t out[SRP_HASH_BYTES],
                        const void *p1, size_t l1,
                        const void *p2, size_t l2,
                        const void *p3, size_t l3,
                        const void *p4, size_t l4,
                        const void *p5, size_t l5,
                        const void *p6, size_t l6) {
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) return -1;
    unsigned int out_len = 0;
    int ok = EVP_DigestInit_ex(ctx, EVP_sha512(), NULL) == 1;
    if (ok && p1 && l1 > 0) ok = EVP_DigestUpdate(ctx, p1, l1) == 1;
    if (ok && p2 && l2 > 0) ok = EVP_DigestUpdate(ctx, p2, l2) == 1;
    if (ok && p3 && l3 > 0) ok = EVP_DigestUpdate(ctx, p3, l3) == 1;
    if (ok && p4 && l4 > 0) ok = EVP_DigestUpdate(ctx, p4, l4) == 1;
    if (ok && p5 && l5 > 0) ok = EVP_DigestUpdate(ctx, p5, l5) == 1;
    if (ok && p6 && l6 > 0) ok = EVP_DigestUpdate(ctx, p6, l6) == 1;
    if (ok) ok = EVP_DigestFinal_ex(ctx, out, &out_len) == 1 && out_len == SRP_HASH_BYTES;
    EVP_MD_CTX_free(ctx);
    return ok ? 0 : -1;
}

ap2_hap_srp_t *ap2_hap_srp_new(void) {
    return (ap2_hap_srp_t *)calloc(1, sizeof(ap2_hap_srp_t));
}

void ap2_hap_srp_free(ap2_hap_srp_t *srp) {
    if (!srp) return;
    OPENSSL_cleanse(srp, sizeof(*srp));
    free(srp);
}

static void hash_multiplier(uint8_t out[SRP_HASH_BYTES]) {
    uint8_t padded_g[AP2_SRP_PRIME_BYTES];
    memset(padded_g, 0, sizeof(padded_g));
    padded_g[AP2_SRP_PRIME_BYTES - 1] = SRP_GENERATOR;
    sha512_parts(out, kGroupPrime, sizeof(kGroupPrime), padded_g, sizeof(padded_g),
                 NULL, 0, NULL, 0, NULL, 0, NULL, 0);
}

static void xor_bytes(uint8_t *out, const uint8_t *a, const uint8_t *b, size_t len) {
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(a[i] ^ b[i]);
}

static int bn_to_padded(const BIGNUM *bn, uint8_t out[AP2_SRP_PRIME_BYTES]) {
    return BN_bn2binpad(bn, out, AP2_SRP_PRIME_BYTES) == AP2_SRP_PRIME_BYTES ? 0 : -1;
}

int ap2_hap_srp_start(ap2_hap_srp_t *srp, const char *username, const char *password) {
    if (!srp || !username || !password) return -1;
    srp->started = 0;
    srp->verified = 0;

    if (RAND_bytes(srp->salt, sizeof(srp->salt)) != 1 ||
        RAND_bytes(srp->ephemeral, sizeof(srp->ephemeral)) != 1) {
        return -1;
    }

    if (sha512_bytes(username, strlen(username), srp->user_hash) != 0) return -1;

    /* x = H(s | H(I ":" P)) */
    uint8_t inner[SRP_HASH_BYTES];
    uint8_t x_hash[SRP_HASH_BYTES];
    if (sha512_parts(inner, username, strlen(username), ":", 1, password, strlen(password),
                     NULL, 0, NULL, 0, NULL, 0) != 0 ||
        sha512_parts(x_hash, srp->salt, sizeof(srp->salt), inner, sizeof(inner),
                     NULL, 0, NULL, 0, NULL, 0, NULL, 0) != 0) {
        OPENSSL_cleanse(inner, sizeof(inner));
        return -1;
    }
    OPENSSL_cleanse(inner, sizeof(inner));

    uint8_t k_hash[SRP_HASH_BYTES];
    hash_multiplier(k_hash);

    BN_CTX *bn_ctx = BN_CTX_new();
    BIGNUM *N = BN_bin2bn(kGroupPrime, sizeof(kGroupPrime), NULL);
    BIGNUM *g = BN_new();
    BIGNUM *x = BN_bin2bn(x_hash, sizeof(x_hash), NULL);
    BIGNUM *b = BN_bin2bn(srp->ephemeral, sizeof(srp->ephemeral), NULL);
    BIGNUM *k = BN_bin2bn(k_hash, sizeof(k_hash), NULL);
    BIGNUM *v = BN_new();
    BIGNUM *kv = BN_new();
    BIGNUM *gb = BN_new();
    BIGNUM *B = BN_new();
    int rc = -1;

    if (bn_ctx && N && g && x && b && k && v && kv && gb && B &&
        BN_set_word(g, SRP_GENERATOR) == 1 &&
        BN_mod_exp(v, g, x, N, bn_ctx) == 1 &&
        BN_mod_exp(gb, g, b, N, bn_ctx) == 1 &&
        BN_mod_mul(kv, k, v, N, bn_ctx) == 1 &&
        BN_mod_add(B, kv, gb, N, bn_ctx) == 1 &&
        bn_to_padded(v, srp->verifier) == 0 &&
        bn_to_padded(B, srp->pub_b) == 0) {
        srp->started = 1;
        rc = 0;
    }

    OPENSSL_cleanse(x_hash, sizeof(x_hash));
    BN_clear_free(x);
    BN_clear_free(b);
    BN_free(N);
    BN_free(g);
    BN_free(k);
    BN_free(v);
    BN_free(kv);
    BN_free(gb);
    BN_free(B);
    BN_CTX_free(bn_ctx);
    return rc;
}

const uint8_t *ap2_hap_srp_salt(const ap2_hap_srp_t *srp) {
    return srp ? srp->salt : NULL;
}

const uint8_t *ap2_hap_srp_public_key(const ap2_hap_srp_t *srp, size_t *out_len) {
    if (!srp || !srp->started) return NULL;
    if (out_len) *out_len = AP2_SRP_PRIME_BYTES;
    return srp->pub_b;
}

int ap2_hap_srp_verify_client(ap2_hap_srp_t *srp,
                              const uint8_t *client_pub, size_t client_pub_len,
                              const uint8_t *client_proof, size_t client_proof_len) {
    if (!srp || !srp->started || !client_pub || client_pub_len == 0 ||
        client_pub_len > AP2_SRP_PRIME_BYTES || !client_proof ||
        client_proof_len != AP2_SRP_PROOF_BYTES) {
        return -1;
    }

    BN_CTX *bn_ctx = BN_CTX_new();
    BIGNUM *N = BN_bin2bn(kGroupPrime, sizeof(kGroupPrime), NULL);
    BIGNUM *A = BN_bin2bn(client_pub, (int)client_pub_len, NULL);
    BIGNUM *rem = BN_new();
    BIGNUM *u = NULL, *v = NULL, *b = NULL, *vu = NULL, *avu = NULL, *S = NULL;
    int rc = -1;

    if (!bn_ctx || !N || !A || !rem) goto cleanup;

    /* Reject A mod N == 0 */
    if (BN_mod(rem, A, N, bn_ctx) != 1 || BN_is_zero(rem)) goto cleanup;
    if (bn_to_padded(A, srp->pub_a) != 0) goto cleanup;

    /* u = H(PAD(A) | PAD(B)) */
    uint8_t u_hash[SRP_HASH_BYTES];
    if (sha512_parts(u_hash, srp->pub_a, AP2_SRP_PRIME_BYTES, srp->pub_b, AP2_SRP_PRIME_BYTES,
                     NULL, 0, NULL, 0, NULL, 0, NULL, 0) != 0) {
        goto cleanup;
    }

    u = BN_bin2bn(u_hash, sizeof(u_hash), NULL);
    v = BN_bin2bn(srp->verifier, sizeof(srp->verifier), NULL);
    b = BN_bin2bn(srp->ephemeral, sizeof(srp->ephemeral), NULL);
    vu = BN_new();
    avu = BN_new();
    S = BN_new();
    if (!u || BN_is_zero(u) || !v || !b || !vu || !avu || !S) goto cleanup;

    /* S = (A * v^u)^b mod N */
    if (BN_mod_exp(vu, v, u, N, bn_ctx) != 1 ||
        BN_mod_mul(avu, A, vu, N, bn_ctx) != 1 ||
        BN_mod_exp(S, avu, b, N, bn_ctx) != 1 ||
        bn_to_padded(S, srp->premaster) != 0) {
        goto cleanup;
    }

    /* K = H(S) and M1/M2 verification:
     * RFC 5054 / HAP uses H(g) over the single byte {0x05}, and clients may
     * strip leading zeros from S, A, or B. Check the valid variants just like
     * airplay-esp32's srp.c. */
    uint8_t h_n[SRP_HASH_BYTES], h_g[SRP_HASH_BYTES], h_ng[SRP_HASH_BYTES];
    const uint8_t g_byte = SRP_GENERATOR;
    if (sha512_bytes(kGroupPrime, sizeof(kGroupPrime), h_n) != 0 ||
        sha512_bytes(&g_byte, 1, h_g) != 0) {
        goto cleanup;
    }
    xor_bytes(h_ng, h_n, h_g, sizeof(h_ng));

    size_t zeros_s = 0;
    while (zeros_s < AP2_SRP_PRIME_BYTES && srp->premaster[zeros_s] == 0) zeros_s++;
    size_t zeros_a = 0;
    while (zeros_a < AP2_SRP_PRIME_BYTES && srp->pub_a[zeros_a] == 0) zeros_a++;
    size_t zeros_b = 0;
    while (zeros_b < AP2_SRP_PRIME_BYTES && srp->pub_b[zeros_b] == 0) zeros_b++;
    int ab_differ = (zeros_a > 0 || zeros_b > 0) ? 1 : 0;

    uint8_t cand_key[AP2_SRP_SESSION_KEY_BYTES];
    uint8_t cand_m1[SRP_HASH_BYTES];
    uint8_t cand_m2[SRP_HASH_BYTES];
    int matched = 0;

    for (int pad_s = 1; pad_s >= (zeros_s ? 0 : 1) && !matched; pad_s--) {
        size_t skip_s = pad_s ? 0 : zeros_s;
        if (sha512_bytes(srp->premaster + skip_s, AP2_SRP_PRIME_BYTES - skip_s, cand_key) != 0) {
            goto cleanup;
        }
        for (int pad_ab = 0; pad_ab <= ab_differ && !matched; pad_ab++) {
            size_t skip_a = pad_ab ? 0 : zeros_a;
            size_t skip_b = pad_ab ? 0 : zeros_b;
            if (sha512_parts(cand_m1,
                             h_ng, sizeof(h_ng),
                             srp->user_hash, sizeof(srp->user_hash),
                             srp->salt, sizeof(srp->salt),
                             srp->pub_a + skip_a, AP2_SRP_PRIME_BYTES - skip_a,
                             srp->pub_b + skip_b, AP2_SRP_PRIME_BYTES - skip_b,
                             cand_key, sizeof(cand_key)) != 0) {
                goto cleanup;
            }
            if (CRYPTO_memcmp(cand_m1, client_proof, AP2_SRP_PROOF_BYTES) == 0) {
                if (sha512_parts(cand_m2,
                                 srp->pub_a + skip_a, AP2_SRP_PRIME_BYTES - skip_a,
                                 cand_m1, sizeof(cand_m1),
                                 cand_key, sizeof(cand_key),
                                 NULL, 0, NULL, 0, NULL, 0) != 0) {
                    goto cleanup;
                }
                memcpy(srp->session_key, cand_key, sizeof(srp->session_key));
                memcpy(srp->server_proof, cand_m2, sizeof(srp->server_proof));
                matched = 1;
            }
        }
    }
    OPENSSL_cleanse(cand_key, sizeof(cand_key));
    OPENSSL_cleanse(cand_m1, sizeof(cand_m1));
    OPENSSL_cleanse(cand_m2, sizeof(cand_m2));

    if (!matched) {
        goto cleanup;
    }

    srp->verified = 1;
    rc = 0;

cleanup:
    BN_clear_free(S);
    BN_clear_free(b);
    BN_free(avu);
    BN_free(vu);
    BN_free(v);
    BN_free(u);
    BN_free(rem);
    BN_free(A);
    BN_free(N);
    BN_CTX_free(bn_ctx);
    return rc;
}

const uint8_t *ap2_hap_srp_server_proof(const ap2_hap_srp_t *srp) {
    return (srp && srp->verified) ? srp->server_proof : NULL;
}

const uint8_t *ap2_hap_srp_session_key(const ap2_hap_srp_t *srp, size_t *out_len) {
    if (!srp || !srp->verified) return NULL;
    if (out_len) *out_len = AP2_SRP_SESSION_KEY_BYTES;
    return srp->session_key;
}
