#include "rm/crypto/xtea.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"

#define RM_XTEA_DELTA 0x9E3779B9u

void rm_xtea_block_encrypt(uint32_t v[2], const uint32_t key[4])
{
    uint32_t v0 = v[0];
    uint32_t v1 = v[1];
    uint32_t sum = 0u;
    uint32_t i;

    for (i = 0u; i < RM_XTEA_ROUNDS; ++i) {
        sum += RM_XTEA_DELTA;
        v0 += (key[0] + (v1 << 4)) ^ (v1 + sum) ^ (key[1] + (v1 >> 5));
        v1 += (key[2] + (v0 << 4)) ^ (v0 + sum) ^ (key[3] + (v0 >> 5));
    }
    v[0] = v0;
    v[1] = v1;
}

void rm_xtea_init(rm_xtea_ctx_t *ctx, const uint8_t key[RM_XTEA_KEY_LEN],
                  const uint8_t iv[RM_XTEA_IV_LEN])
{
    size_t i;

    for (i = 0u; i < 4u; ++i) {
        ctx->key[i] = rm_get_le32(&key[i * 4u]);
    }
    for (i = 0u; i < 2u; ++i) {
        ctx->iv[i] = rm_get_le32(&iv[i * 4u]);
    }
}

static void xtea_xor_block(uint8_t *out, const uint8_t *in, const uint32_t pad[2])
{
    uint8_t stream[RM_XTEA_BLOCK_LEN];
    size_t i;

    rm_put_le32(&stream[0], pad[0]);
    rm_put_le32(&stream[4], pad[1]);
    for (i = 0u; i < RM_XTEA_BLOCK_LEN; ++i) {
        out[i] = (uint8_t)(in[i] ^ stream[i]);
    }
}

static void xtea_cbc(const rm_xtea_ctx_t *ctx, const uint8_t *in, uint8_t *out,
                     size_t len, bool decrypt)
{
    uint32_t prev[2];
    size_t off = 0u;

    prev[0] = ctx->iv[0];
    prev[1] = ctx->iv[1];

    while ((len - off) >= RM_XTEA_BLOCK_LEN) {
        uint8_t cipher[RM_XTEA_BLOCK_LEN];
        uint32_t pad[2];

        pad[0] = prev[0];
        pad[1] = prev[1];
        rm_xtea_block_encrypt(pad, ctx->key);

        if (decrypt) {
            memcpy(cipher, &in[off], sizeof(cipher));
            xtea_xor_block(&out[off], cipher, pad);
            prev[0] = rm_get_le32(&cipher[0]);
            prev[1] = rm_get_le32(&cipher[4]);
        } else {
            xtea_xor_block(&out[off], &in[off], pad);
            prev[0] = rm_get_le32(&out[off]);
            prev[1] = rm_get_le32(&out[off + 4u]);
        }
        off += RM_XTEA_BLOCK_LEN;
    }

    if (off < len) {
        uint8_t plain[RM_XTEA_BLOCK_LEN] = {0};
        uint8_t cipher[RM_XTEA_BLOCK_LEN] = {0};
        uint32_t pad[2];
        size_t remain = len - off;

        if (decrypt) {
            memcpy(cipher, &in[off], remain);
        } else {
            memcpy(plain, &in[off], remain);
        }

        pad[0] = prev[0];
        pad[1] = prev[1];
        rm_xtea_block_encrypt(pad, ctx->key);

        if (decrypt) {
            xtea_xor_block(plain, cipher, pad);
            memcpy(&out[off], plain, remain);
        } else {
            xtea_xor_block(cipher, plain, pad);
            memcpy(&out[off], cipher, remain);
        }
    }
}

void rm_xtea_cbc_encrypt(const rm_xtea_ctx_t *ctx, const uint8_t *in,
                         uint8_t *out, size_t len)
{
    xtea_cbc(ctx, in, out, len, false);
}

void rm_xtea_cbc_decrypt(const rm_xtea_ctx_t *ctx, const uint8_t *in,
                         uint8_t *out, size_t len)
{
    xtea_cbc(ctx, in, out, len, true);
}
