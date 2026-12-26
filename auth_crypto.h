#ifndef AUTH_CRYPTO_H
#define AUTH_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#define AUTH_SHA256_LEN 32
#define AUTH_SALT_LEN 16
#define AUTH_DEFAULT_ITERATIONS 100000u

void auth_secure_zero(void *ptr, size_t len);
int auth_ct_mem_equal(const uint8_t *a, const uint8_t *b, size_t len);

void auth_sha256(const uint8_t *data, size_t len, uint8_t out[AUTH_SHA256_LEN]);
void auth_hmac_sha256(const uint8_t *key, size_t key_len,
                      const uint8_t *data, size_t data_len,
                      uint8_t out[AUTH_SHA256_LEN]);
void auth_pbkdf2_hmac_sha256(const uint8_t *password, size_t password_len,
                             const uint8_t *salt, size_t salt_len,
                             uint32_t iterations,
                             uint8_t *dk, size_t dk_len);

int auth_random_bytes(uint8_t *out, size_t len);
void auth_bytes_to_hex(const uint8_t *in, size_t len, char *out);
int auth_hex_to_bytes(const char *hex, uint8_t *out, size_t out_len);

#endif
