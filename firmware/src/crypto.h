#pragma once

#include <stddef.h>
#include <stdint.h>

// AES-128-GCM. Associated data is the five header bytes that relays do not change.
bool gcmEncrypt(const uint8_t key[16], const uint8_t nonce[12], const uint8_t* aad, size_t aad_len,
                const uint8_t* plain, size_t len, uint8_t* cipher, uint8_t tag[16]);

bool gcmDecrypt(const uint8_t key[16], const uint8_t nonce[12], const uint8_t* aad, size_t aad_len,
                const uint8_t* cipher, size_t len, const uint8_t tag[16], uint8_t* plain);
