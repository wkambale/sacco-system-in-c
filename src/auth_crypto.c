#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "auth_crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif

typedef struct
{
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} Sha256Ctx;

static const uint32_t k_sha256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static uint32_t rotr32(uint32_t x, unsigned int n)
{
    return (x >> n) | (x << (32u - n));
}

void auth_secure_zero(void *ptr, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len-- > 0)
    {
        *p++ = 0;
    }
}

int auth_ct_mem_equal(const uint8_t *a, const uint8_t *b, size_t len)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < len; i++)
    {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0;
}

static void sha256_transform(Sha256Ctx *ctx, const uint8_t block[64])
{
    uint32_t m[64];
    uint32_t a, b, c, d, e, f, g, h;

    for (size_t i = 0; i < 16; i++)
    {
        m[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (size_t i = 16; i < 64; i++)
    {
        uint32_t s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }

    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];

    for (size_t i = 0; i < 64; i++)
    {
        uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + s1 + ch + k_sha256[i] + m[i];
        uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;

    auth_secure_zero(m, sizeof(m));
}

static void sha256_init(Sha256Ctx *ctx)
{
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
}

static void sha256_update(Sha256Ctx *ctx, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64)
        {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final(Sha256Ctx *ctx, uint8_t out[AUTH_SHA256_LEN])
{
    size_t i = ctx->datalen;

    if (ctx->datalen < 56)
    {
        ctx->data[i++] = 0x80u;
        while (i < 56)
            ctx->data[i++] = 0;
    }
    else
    {
        ctx->data[i++] = 0x80u;
        while (i < 64)
            ctx->data[i++] = 0;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }

    ctx->bitlen += (uint64_t)ctx->datalen * 8u;
    ctx->data[63] = (uint8_t)(ctx->bitlen);
    ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
    ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
    ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
    ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
    ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
    ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
    ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
    sha256_transform(ctx, ctx->data);

    for (i = 0; i < 4; i++)
    {
        out[i] = (uint8_t)((ctx->state[0] >> (24u - i * 8u)) & 0xffu);
        out[i + 4] = (uint8_t)((ctx->state[1] >> (24u - i * 8u)) & 0xffu);
        out[i + 8] = (uint8_t)((ctx->state[2] >> (24u - i * 8u)) & 0xffu);
        out[i + 12] = (uint8_t)((ctx->state[3] >> (24u - i * 8u)) & 0xffu);
        out[i + 16] = (uint8_t)((ctx->state[4] >> (24u - i * 8u)) & 0xffu);
        out[i + 20] = (uint8_t)((ctx->state[5] >> (24u - i * 8u)) & 0xffu);
        out[i + 24] = (uint8_t)((ctx->state[6] >> (24u - i * 8u)) & 0xffu);
        out[i + 28] = (uint8_t)((ctx->state[7] >> (24u - i * 8u)) & 0xffu);
    }

    auth_secure_zero(ctx, sizeof(*ctx));
}

void auth_sha256(const uint8_t *data, size_t len, uint8_t out[AUTH_SHA256_LEN])
{
    Sha256Ctx ctx;
    sha256_init(&ctx);
    if (len > 0)
        sha256_update(&ctx, data, len);
    sha256_final(&ctx, out);
}

void auth_hmac_sha256(const uint8_t *key, size_t key_len,
                      const uint8_t *data, size_t data_len,
                      uint8_t out[AUTH_SHA256_LEN])
{
    uint8_t k_block[64];
    uint8_t ipad[64];
    uint8_t opad[64];
    uint8_t inner[AUTH_SHA256_LEN];
    Sha256Ctx ctx;

    memset(k_block, 0, sizeof(k_block));
    if (key_len > sizeof(k_block))
    {
        auth_sha256(key, key_len, k_block);
    }
    else if (key_len > 0)
    {
        memcpy(k_block, key, key_len);
    }

    for (size_t i = 0; i < 64; i++)
    {
        ipad[i] = (uint8_t)(k_block[i] ^ 0x36u);
        opad[i] = (uint8_t)(k_block[i] ^ 0x5cu);
    }

    sha256_init(&ctx);
    sha256_update(&ctx, ipad, sizeof(ipad));
    if (data_len > 0)
        sha256_update(&ctx, data, data_len);
    sha256_final(&ctx, inner);

    sha256_init(&ctx);
    sha256_update(&ctx, opad, sizeof(opad));
    sha256_update(&ctx, inner, sizeof(inner));
    sha256_final(&ctx, out);

    auth_secure_zero(k_block, sizeof(k_block));
    auth_secure_zero(ipad, sizeof(ipad));
    auth_secure_zero(opad, sizeof(opad));
    auth_secure_zero(inner, sizeof(inner));
}

void auth_pbkdf2_hmac_sha256(const uint8_t *password, size_t password_len,
                             const uint8_t *salt, size_t salt_len,
                             uint32_t iterations,
                             uint8_t *dk, size_t dk_len)
{
    uint8_t u[AUTH_SHA256_LEN];
    uint8_t t[AUTH_SHA256_LEN];
    uint8_t salt_block[128 + 4];
    size_t pos = 0;
    uint32_t block_index = 1;

    while (pos < dk_len)
    {
        size_t copy_len = dk_len - pos;
        if (copy_len > AUTH_SHA256_LEN)
            copy_len = AUTH_SHA256_LEN;

        if (salt_len <= 128)
        {
            if (salt_len > 0)
                memcpy(salt_block, salt, salt_len);
            salt_block[salt_len] = (uint8_t)(block_index >> 24);
            salt_block[salt_len + 1] = (uint8_t)(block_index >> 16);
            salt_block[salt_len + 2] = (uint8_t)(block_index >> 8);
            salt_block[salt_len + 3] = (uint8_t)(block_index);
            auth_hmac_sha256(password, password_len, salt_block, salt_len + 4, u);
        }
        else
        {
            uint8_t idx_bytes[4];
            uint8_t k_block[64];
            uint8_t ipad[64];
            uint8_t opad[64];
            uint8_t inner[AUTH_SHA256_LEN];
            Sha256Ctx ctx;

            idx_bytes[0] = (uint8_t)(block_index >> 24);
            idx_bytes[1] = (uint8_t)(block_index >> 16);
            idx_bytes[2] = (uint8_t)(block_index >> 8);
            idx_bytes[3] = (uint8_t)(block_index);

            memset(k_block, 0, sizeof(k_block));
            if (password_len > sizeof(k_block))
                auth_sha256(password, password_len, k_block);
            else if (password_len > 0)
                memcpy(k_block, password, password_len);
            for (size_t i = 0; i < 64; i++)
            {
                ipad[i] = (uint8_t)(k_block[i] ^ 0x36u);
                opad[i] = (uint8_t)(k_block[i] ^ 0x5cu);
            }
            sha256_init(&ctx);
            sha256_update(&ctx, ipad, sizeof(ipad));
            sha256_update(&ctx, salt, salt_len);
            sha256_update(&ctx, idx_bytes, 4);
            sha256_final(&ctx, inner);

            sha256_init(&ctx);
            sha256_update(&ctx, opad, sizeof(opad));
            sha256_update(&ctx, inner, sizeof(inner));
            sha256_final(&ctx, u);

            auth_secure_zero(k_block, sizeof(k_block));
            auth_secure_zero(ipad, sizeof(ipad));
            auth_secure_zero(opad, sizeof(opad));
            auth_secure_zero(inner, sizeof(inner));
        }

        memcpy(t, u, AUTH_SHA256_LEN);
        for (uint32_t j = 1; j < iterations; j++)
        {
            uint8_t next_u[AUTH_SHA256_LEN];
            auth_hmac_sha256(password, password_len, u, AUTH_SHA256_LEN, next_u);
            memcpy(u, next_u, AUTH_SHA256_LEN);
            for (size_t k = 0; k < AUTH_SHA256_LEN; k++)
                t[k] ^= u[k];
            auth_secure_zero(next_u, sizeof(next_u));
        }

        memcpy(dk + pos, t, copy_len);
        pos += copy_len;
        block_index++;
    }

    auth_secure_zero(u, sizeof(u));
    auth_secure_zero(t, sizeof(t));
    auth_secure_zero(salt_block, sizeof(salt_block));
}

int auth_random_bytes(uint8_t *out, size_t len)
{
#if defined(_WIN32)
    return BCryptGenRandom(NULL, out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? 0 : -1;
#else
    int fd = open("/dev/urandom", O_RDONLY);
    size_t got = 0;
    if (fd < 0)
        return -1;
    while (got < len)
    {
        ssize_t n = read(fd, out + got, len - got);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            close(fd);
            return -1;
        }
        if (n == 0)
        {
            close(fd);
            return -1;
        }
        got += (size_t)n;
    }
    close(fd);
    return 0;
#endif
}

void auth_bytes_to_hex(const uint8_t *in, size_t len, char *out)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++)
    {
        out[i * 2] = digits[(in[i] >> 4) & 0x0fu];
        out[i * 2 + 1] = digits[in[i] & 0x0fu];
    }
    out[len * 2] = '\0';
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

int auth_hex_to_bytes(const char *hex, uint8_t *out, size_t out_len)
{
    if (strlen(hex) != out_len * 2)
        return -1;
    for (size_t i = 0; i < out_len; i++)
    {
        int hi = hex_val(hex[i * 2]);
        int lo = hex_val(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}
