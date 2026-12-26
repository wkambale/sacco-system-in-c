#include "../src/auth_crypto.h"

#include <stdio.h>
#include <string.h>

static int assert_hex(const char *label, const uint8_t *got, size_t len, const char *expected)
{
    char hex[129];
    auth_bytes_to_hex(got, len, hex);
    if (strcmp(hex, expected) != 0)
    {
        fprintf(stderr, "Fail %s\n  expected: %s\n  got:      %s\n", label, expected, hex);
        return 1;
    }
    return 0;
}

int main(void)
{
    int failures = 0;
    uint8_t digest[AUTH_SHA256_LEN];
    uint8_t dk[32];
    uint8_t r1[16];
    uint8_t r2[16];
    uint8_t decoded[16];
    char hex[33];

    /* Fips 180-4 sha-256 test vectors */
    auth_sha256((const uint8_t *)"", 0, digest);
    failures += assert_hex("sha256 empty", digest, 32,
                           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    auth_sha256((const uint8_t *)"abc", 3, digest);
    failures += assert_hex("sha256 abc", digest, 32,
                           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    /* Rfc 4231 hmac-sha-256 test case 2 */
    auth_hmac_sha256((const uint8_t *)"Jefe", 4,
                     (const uint8_t *)"what do ya want for nothing?", 28, digest);
    failures += assert_hex("hmac-sha256 rfc4231 case 2", digest, 32,
                           "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");

    /* Pbkdf2-hmac-sha-256 test vectors */
    auth_pbkdf2_hmac_sha256((const uint8_t *)"password", 8,
                            (const uint8_t *)"salt", 4, 1, dk, 32);
    failures += assert_hex("pbkdf2 iter 1", dk, 32,
                           "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");

    auth_pbkdf2_hmac_sha256((const uint8_t *)"password", 8,
                            (const uint8_t *)"salt", 4, 2, dk, 32);
    failures += assert_hex("pbkdf2 iter 2", dk, 32,
                           "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");

    auth_pbkdf2_hmac_sha256((const uint8_t *)"password", 8,
                            (const uint8_t *)"salt", 4, 4096, dk, 32);
    failures += assert_hex("pbkdf2 iter 4096", dk, 32,
                           "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

    /* Constant-time equality */
    if (!auth_ct_mem_equal(dk, dk, sizeof(dk)))
    {
        fprintf(stderr, "Fail ct_mem_equal identical\n");
        failures++;
    }
    memcpy(r1, dk, sizeof(r1));
    memcpy(r2, dk, sizeof(r2));
    r2[15] ^= 0x01u;
    if (auth_ct_mem_equal(r1, r2, sizeof(r1)))
    {
        fprintf(stderr, "Fail ct_mem_equal diff\n");
        failures++;
    }

    /* Random bytes and hex round-trip */
    if (auth_random_bytes(r1, sizeof(r1)) != 0 || auth_random_bytes(r2, sizeof(r2)) != 0)
    {
        fprintf(stderr, "Fail random_bytes call\n");
        failures++;
    }
    else if (auth_ct_mem_equal(r1, r2, sizeof(r1)))
    {
        fprintf(stderr, "Fail random_bytes collision\n");
        failures++;
    }

    auth_bytes_to_hex(r1, sizeof(r1), hex);
    if (auth_hex_to_bytes(hex, decoded, sizeof(decoded)) != 0 ||
        !auth_ct_mem_equal(r1, decoded, sizeof(r1)))
    {
        fprintf(stderr, "Fail hex round trip\n");
        failures++;
    }
    if (auth_hex_to_bytes("zz", decoded, 1) == 0)
    {
        fprintf(stderr, "Fail hex invalid rejected\n");
        failures++;
    }

    if (failures == 0)
    {
        printf("All crypto tests passed\n");
        return 0;
    }
    return 1;
}
