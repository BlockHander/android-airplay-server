#include "ap2_hap_crypto.h"

#include <string.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

static void make_label_nonce(const char label[8], uint8_t nonce[AP2_HAP_NONCE_LEN]) {
    memset(nonce, 0, AP2_HAP_NONCE_LEN);
    memcpy(nonce + 4, label, 8);
}

int ap2_hap_hkdf_sha512(const uint8_t *salt, size_t salt_len,
                        const uint8_t *ikm, size_t ikm_len,
                        const uint8_t *info, size_t info_len,
                        uint8_t *okm, size_t okm_len) {
    if (!okm || okm_len == 0 || okm_len > 255u * 64u) return -1;

    uint8_t prk[64];
    unsigned int prk_len = 0;
    if (!HMAC(EVP_sha512(), salt, (int)salt_len, ikm, ikm_len, prk, &prk_len) || prk_len != 64) {
        OPENSSL_cleanse(prk, sizeof(prk));
        return -1;
    }

    uint8_t block[64];
    size_t done = 0;
    uint8_t counter = 0;
    int rc = 0;

    while (done < okm_len) {
        counter++;
        EVP_MAC *mac = EVP_MAC_fetch(NULL, "HMAC", NULL);
        EVP_MAC_CTX *ctx = mac ? EVP_MAC_CTX_new(mac) : NULL;
        OSSL_PARAM params[2] = {
            OSSL_PARAM_construct_utf8_string("digest", "SHA512", 0),
            OSSL_PARAM_construct_end()
        };
        if (!ctx || EVP_MAC_init(ctx, prk, sizeof(prk), params) != 1) {
            if (ctx) EVP_MAC_CTX_free(ctx);
            if (mac) EVP_MAC_free(mac);
            rc = -1;
            break;
        }
        if (counter > 1) EVP_MAC_update(ctx, block, sizeof(block));
        if (info && info_len > 0) EVP_MAC_update(ctx, info, info_len);
        EVP_MAC_update(ctx, &counter, 1);

        size_t out_l = sizeof(block);
        if (EVP_MAC_final(ctx, block, &out_l, sizeof(block)) != 1 || out_l != 64) {
            EVP_MAC_CTX_free(ctx);
            EVP_MAC_free(mac);
            rc = -1;
            break;
        }
        EVP_MAC_CTX_free(ctx);
        EVP_MAC_free(mac);

        size_t take = okm_len - done;
        if (take > sizeof(block)) take = sizeof(block);
        memcpy(okm + done, block, take);
        done += take;
    }

    OPENSSL_cleanse(prk, sizeof(prk));
    OPENSSL_cleanse(block, sizeof(block));
    return rc;
}

int ap2_hap_aead_seal(const uint8_t key[AP2_HAP_KEY_LEN], const char label[8],
                      const uint8_t *plain, size_t plain_len,
                      uint8_t *cipher) {
    if (!key || !label || !cipher || (plain_len > 0 && !plain)) return -1;

    uint8_t nonce[AP2_HAP_NONCE_LEN];
    make_label_nonce(label, nonce);

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return -1;

    int outl = 0, finall = 0;
    int ok = EVP_EncryptInit_ex(ctx, EVP_chacha20_poly1305(), NULL, NULL, NULL) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, AP2_HAP_NONCE_LEN, NULL) == 1 &&
             EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) == 1;
    if (ok && plain_len > 0) {
        ok = EVP_EncryptUpdate(ctx, cipher, &outl, plain, (int)plain_len) == 1;
    }
    if (ok) {
        ok = EVP_EncryptFinal_ex(ctx, cipher + outl, &finall) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, AP2_HAP_TAG_LEN,
                                 cipher + outl + finall) == 1;
    }
    EVP_CIPHER_CTX_free(ctx);
    return ok ? 0 : -1;
}

int ap2_hap_aead_open(const uint8_t key[AP2_HAP_KEY_LEN], const char label[8],
                      const uint8_t *cipher, size_t cipher_len,
                      uint8_t *plain) {
    if (!key || !label || !cipher || cipher_len < AP2_HAP_TAG_LEN) return -1;
    size_t body_len = cipher_len - AP2_HAP_TAG_LEN;
    if (body_len > 0 && !plain) return -1;

    uint8_t nonce[AP2_HAP_NONCE_LEN];
    make_label_nonce(label, nonce);

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return -1;

    int outl = 0, finall = 0;
    int ok = EVP_DecryptInit_ex(ctx, EVP_chacha20_poly1305(), NULL, NULL, NULL) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, AP2_HAP_NONCE_LEN, NULL) == 1 &&
             EVP_DecryptInit_ex(ctx, NULL, NULL, key, nonce) == 1;
    if (ok && body_len > 0) {
        ok = EVP_DecryptUpdate(ctx, plain, &outl, cipher, (int)body_len) == 1;
    }
    if (ok) {
        uint8_t tag[AP2_HAP_TAG_LEN];
        memcpy(tag, cipher + body_len, AP2_HAP_TAG_LEN);
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, AP2_HAP_TAG_LEN, tag) == 1 &&
             EVP_DecryptFinal_ex(ctx, plain + outl, &finall) == 1;
        OPENSSL_cleanse(tag, sizeof(tag));
    }
    EVP_CIPHER_CTX_free(ctx);
    return ok ? 0 : -1;
}

int ap2_hap_aead_seal_aad(const uint8_t key[AP2_HAP_KEY_LEN],
                          const uint8_t nonce[AP2_HAP_NONCE_LEN],
                          const uint8_t *aad, size_t aad_len,
                          const uint8_t *plain, size_t plain_len,
                          uint8_t *cipher, uint8_t tag[AP2_HAP_TAG_LEN]) {
    if (!key || !nonce || !tag || (plain_len > 0 && (!plain || !cipher))) return -1;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return -1;
    int outl = 0, finall = 0;
    int ok = EVP_EncryptInit_ex(ctx, EVP_chacha20_poly1305(), NULL, NULL, NULL) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, AP2_HAP_NONCE_LEN, NULL) == 1 &&
             EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) == 1;
    if (ok && aad && aad_len > 0) {
        int aad_out = 0;
        ok = EVP_EncryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) == 1;
    }
    if (ok && plain_len > 0) {
        ok = EVP_EncryptUpdate(ctx, cipher, &outl, plain, (int)plain_len) == 1;
    }
    if (ok) {
        ok = EVP_EncryptFinal_ex(ctx, cipher + outl, &finall) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, AP2_HAP_TAG_LEN, tag) == 1;
    }
    EVP_CIPHER_CTX_free(ctx);
    return ok ? 0 : -1;
}

int ap2_hap_aead_open_aad(const uint8_t key[AP2_HAP_KEY_LEN],
                          const uint8_t nonce[AP2_HAP_NONCE_LEN],
                          const uint8_t *aad, size_t aad_len,
                          const uint8_t *cipher, size_t cipher_len,
                          const uint8_t tag[AP2_HAP_TAG_LEN],
                          uint8_t *plain) {
    if (!key || !nonce || !tag || (cipher_len > 0 && (!cipher || !plain))) return -1;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return -1;
    int outl = 0, finall = 0;
    uint8_t tag_copy[AP2_HAP_TAG_LEN];
    memcpy(tag_copy, tag, AP2_HAP_TAG_LEN);
    int ok = EVP_DecryptInit_ex(ctx, EVP_chacha20_poly1305(), NULL, NULL, NULL) == 1 &&
             EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, AP2_HAP_NONCE_LEN, NULL) == 1 &&
             EVP_DecryptInit_ex(ctx, NULL, NULL, key, nonce) == 1;
    if (ok && aad && aad_len > 0) {
        int aad_out = 0;
        ok = EVP_DecryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) == 1;
    }
    if (ok && cipher_len > 0) {
        ok = EVP_DecryptUpdate(ctx, plain, &outl, cipher, (int)cipher_len) == 1;
    }
    if (ok) {
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, AP2_HAP_TAG_LEN, tag_copy) == 1 &&
             EVP_DecryptFinal_ex(ctx, plain + outl, &finall) == 1;
    }
    OPENSSL_cleanse(tag_copy, sizeof(tag_copy));
    EVP_CIPHER_CTX_free(ctx);
    return ok ? 0 : -1;
}

int ap2_hap_ed25519_pubkey(const uint8_t seed[AP2_HAP_KEY_LEN],
                           uint8_t pub_out[AP2_HAP_KEY_LEN]) {
    if (!seed || !pub_out) return -1;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, AP2_HAP_KEY_LEN);
    if (!pkey) return -1;
    size_t len = AP2_HAP_KEY_LEN;
    int ok = EVP_PKEY_get_raw_public_key(pkey, pub_out, &len) == 1 && len == AP2_HAP_KEY_LEN;
    EVP_PKEY_free(pkey);
    return ok ? 0 : -1;
}

int ap2_hap_ed25519_sign(const uint8_t seed[AP2_HAP_KEY_LEN],
                         const uint8_t *msg, size_t msg_len,
                         uint8_t sig_out[AP2_HAP_SIG_LEN]) {
    if (!seed || !sig_out || (msg_len > 0 && !msg)) return -1;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, AP2_HAP_KEY_LEN);
    if (!pkey) return -1;
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    size_t sig_len = AP2_HAP_SIG_LEN;
    int ok = mctx &&
             EVP_DigestSignInit(mctx, NULL, NULL, NULL, pkey) == 1 &&
             EVP_DigestSign(mctx, sig_out, &sig_len, msg, msg_len) == 1 &&
             sig_len == AP2_HAP_SIG_LEN;
    if (mctx) EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return ok ? 0 : -1;
}

int ap2_hap_ed25519_verify(const uint8_t pub[AP2_HAP_KEY_LEN],
                           const uint8_t *msg, size_t msg_len,
                           const uint8_t sig[AP2_HAP_SIG_LEN]) {
    if (!pub || !sig || (msg_len > 0 && !msg)) return -1;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, pub, AP2_HAP_KEY_LEN);
    if (!pkey) return -1;
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    int ok = mctx &&
             EVP_DigestVerifyInit(mctx, NULL, NULL, NULL, pkey) == 1 &&
             EVP_DigestVerify(mctx, sig, AP2_HAP_SIG_LEN, msg, msg_len) == 1;
    if (mctx) EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return ok ? 0 : -1;
}

int ap2_hap_x25519_keypair(uint8_t priv_out[AP2_HAP_KEY_LEN],
                           uint8_t pub_out[AP2_HAP_KEY_LEN]) {
    if (!priv_out || !pub_out) return -1;
    if (RAND_bytes(priv_out, AP2_HAP_KEY_LEN) != 1) return -1;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, priv_out, AP2_HAP_KEY_LEN);
    if (!pkey) return -1;
    size_t len = AP2_HAP_KEY_LEN;
    int ok = EVP_PKEY_get_raw_public_key(pkey, pub_out, &len) == 1 && len == AP2_HAP_KEY_LEN;
    EVP_PKEY_free(pkey);
    return ok ? 0 : -1;
}

int ap2_hap_x25519_shared(const uint8_t priv[AP2_HAP_KEY_LEN],
                          const uint8_t peer_pub[AP2_HAP_KEY_LEN],
                          uint8_t secret_out[AP2_HAP_KEY_LEN]) {
    if (!priv || !peer_pub || !secret_out) return -1;
    EVP_PKEY *my = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, priv, AP2_HAP_KEY_LEN);
    EVP_PKEY *peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, peer_pub, AP2_HAP_KEY_LEN);
    EVP_PKEY_CTX *ctx = (my && peer) ? EVP_PKEY_CTX_new(my, NULL) : NULL;
    size_t slen = AP2_HAP_KEY_LEN;
    int ok = ctx &&
             EVP_PKEY_derive_init(ctx) == 1 &&
             EVP_PKEY_derive_set_peer(ctx, peer) == 1 &&
             EVP_PKEY_derive(ctx, secret_out, &slen) == 1 &&
             slen == AP2_HAP_KEY_LEN;
    if (ctx) EVP_PKEY_CTX_free(ctx);
    if (peer) EVP_PKEY_free(peer);
    if (my) EVP_PKEY_free(my);
    return ok ? 0 : -1;
}
