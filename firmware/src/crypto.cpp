#include "crypto.h"

#include <mbedtls/gcm.h>

bool gcmEncrypt(const uint8_t key[16], const uint8_t nonce[12], const uint8_t* aad, size_t aad_len,
                const uint8_t* plain, size_t len, uint8_t* cipher, uint8_t tag[16]) {
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 128);
    if (rc == 0) {
        rc = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, len, nonce, 12, aad, aad_len, plain,
                                       cipher, 16, tag);
    }
    mbedtls_gcm_free(&ctx);
    return rc == 0;
}

bool gcmDecrypt(const uint8_t key[16], const uint8_t nonce[12], const uint8_t* aad, size_t aad_len,
                const uint8_t* cipher, size_t len, const uint8_t tag[16], uint8_t* plain) {
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 128);
    if (rc == 0) {
        rc = mbedtls_gcm_auth_decrypt(&ctx, len, nonce, 12, aad, aad_len, tag, 16, cipher, plain);
    }
    mbedtls_gcm_free(&ctx);
    return rc == 0;
}
