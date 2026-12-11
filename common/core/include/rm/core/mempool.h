#ifndef RM_CORE_MEMPOOL_H
#define RM_CORE_MEMPOOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef union rm_mp_block rm_mp_block_t;

typedef struct {
    uint8_t *arena;
    size_t arena_size;
    rm_mp_block_t *first;
    size_t used;
    size_t high_water;
} rm_mempool_t;

rm_err_t rm_mempool_init(rm_mempool_t *mp, void *arena, size_t arena_size);
void *rm_mempool_alloc(rm_mempool_t *mp, size_t size);
void rm_mempool_free(rm_mempool_t *mp, void *ptr);
size_t rm_mempool_used(const rm_mempool_t *mp);
size_t rm_mempool_high_water(const rm_mempool_t *mp);
size_t rm_mempool_max_free(const rm_mempool_t *mp);
void rm_mempool_reset(rm_mempool_t *mp);

#ifdef __cplusplus
}
#endif

#endif /* RM_CORE_MEMPOOL_H */
