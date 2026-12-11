#ifndef RM_CRYPTO_XTEA_H
#define RM_CRYPTO_XTEA_H

#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_XTEA_KEY_LEN 16u
#define RM_XTEA_IV_LEN 8u
#define RM_XTEA_BLOCK_LEN 8u
#define RM_XTEA_ROUNDS 16u

typedef struct {
    uint32_t key[4];
    uint32_t iv[2];
} rm_xtea_ctx_t;

void rm_xtea_init(rm_xtea_ctx_t *ctx, const uint8_t key[RM_XTEA_KEY_LEN],
                  const uint8_t iv[RM_XTEA_IV_LEN]);

/* Vendor XTEA variant: 16 rounds, delta 0x9E3779B9, non-standard mixing.
 * The CBC mode is self-inverse: C_i = E'(C_{i-1}) XOR P_i and
 * P_i = E'(C_{i-1}) XOR C_i. Partial trailing blocks are zero-padded and
 * only the original length is written. */
void rm_xtea_block_encrypt(uint32_t v[2], const uint32_t key[4]);
void rm_xtea_cbc_encrypt(const rm_xtea_ctx_t *ctx, const uint8_t *in,
                         uint8_t *out, size_t len);
void rm_xtea_cbc_decrypt(const rm_xtea_ctx_t *ctx, const uint8_t *in,
                         uint8_t *out, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* RM_CRYPTO_XTEA_H */
