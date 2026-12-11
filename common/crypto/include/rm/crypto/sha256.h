#ifndef RM_CRYPTO_SHA256_H
#define RM_CRYPTO_SHA256_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_SHA256_DIGEST_LEN 32u

typedef struct {
    uint32_t state[8];
    uint64_t total_len;
    uint8_t buf[64];
    size_t buf_len;
} rm_sha256_ctx_t;

void rm_sha256_init(rm_sha256_ctx_t *ctx);
void rm_sha256_update(rm_sha256_ctx_t *ctx, const void *data, size_t len);
void rm_sha256_final(rm_sha256_ctx_t *ctx, uint8_t out[RM_SHA256_DIGEST_LEN]);
void rm_sha256(const void *data, size_t len, uint8_t out[RM_SHA256_DIGEST_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* RM_CRYPTO_SHA256_H */
