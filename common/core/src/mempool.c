#include "rm/core/mempool.h"

#include <stddef.h>
#include <stdint.h>

#define RM_MP_ALIGN _Alignof(max_align_t)
#define RM_MP_MIN_SPLIT (sizeof(rm_mp_block_t) + RM_MP_ALIGN)

union rm_mp_block {
    struct {
        size_t size;
        union rm_mp_block *next;
        uint32_t free;
    } s;
    max_align_t align;
};
static size_t align_up(size_t v)
{
    const size_t align = RM_MP_ALIGN;

    if (v > (SIZE_MAX - (align - 1u))) {
        return 0u;
    }
    return (v + (align - 1u)) & ~(align - 1u);
}

static uint8_t *block_payload(rm_mp_block_t *b)
{
    return (uint8_t *)b + sizeof(rm_mp_block_t);
}

static rm_mp_block_t *payload_block(void *p)
{
    return (rm_mp_block_t *)((uint8_t *)p - sizeof(rm_mp_block_t));
}

rm_err_t rm_mempool_init(rm_mempool_t *mp, void *arena, size_t arena_size)
{
    uintptr_t base;
    size_t offset;
    rm_mp_block_t *first;

    if ((mp == NULL) || (arena == NULL)) {
        return RM_ERR_PARAM;
    }

    base = (uintptr_t)arena;
    offset = (size_t)((RM_MP_ALIGN - (base % RM_MP_ALIGN)) % RM_MP_ALIGN);
    if ((offset >= arena_size) ||
        ((arena_size - offset) < (sizeof(rm_mp_block_t) + RM_MP_ALIGN))) {
        return RM_ERR_PARAM;
    }

    mp->arena = (uint8_t *)arena + offset;
    mp->arena_size = arena_size - offset;
    mp->used = 0u;
    mp->high_water = 0u;

    first = (rm_mp_block_t *)mp->arena;
    first->s.size = mp->arena_size - sizeof(rm_mp_block_t);
    first->s.next = NULL;
    first->s.free = 1u;
    mp->first = first;
    return RM_OK;
}

void *rm_mempool_alloc(rm_mempool_t *mp, size_t size)
{
    rm_mp_block_t *b;
    size_t need;

    if ((mp == NULL) || (size == 0u)) {
        return NULL;
    }
    need = align_up(size);
    if (need == 0u) {
        return NULL;
    }

    for (b = mp->first; b != NULL; b = b->s.next) {
        if ((b->s.free != 0u) && (b->s.size >= need)) {
            if ((b->s.size - need) >= RM_MP_MIN_SPLIT) {
                rm_mp_block_t *split =
                    (rm_mp_block_t *)(block_payload(b) + need);
                split->s.size = b->s.size - need - sizeof(rm_mp_block_t);
                split->s.free = 1u;
                split->s.next = b->s.next;
                b->s.next = split;
                b->s.size = need;
            }
            b->s.free = 0u;
            mp->used += b->s.size;
            if (mp->used > mp->high_water) {
                mp->high_water = mp->used;
            }
            return block_payload(b);
        }
    }
    return NULL;
}

static void coalesce_all(rm_mempool_t *mp)
{
    rm_mp_block_t *b = mp->first;

    while ((b != NULL) && (b->s.next != NULL)) {
        if ((b->s.free != 0u) && (b->s.next->s.free != 0u)) {
            rm_mp_block_t *next = b->s.next;
            b->s.size += sizeof(rm_mp_block_t) + next->s.size;
            b->s.next = next->s.next;
        } else {
            b = b->s.next;
        }
    }
}

void rm_mempool_free(rm_mempool_t *mp, void *ptr)
{
    rm_mp_block_t *b;

    if ((mp == NULL) || (ptr == NULL)) {
        return;
    }
    b = payload_block(ptr);
    if (b->s.free != 0u) {
        return;
    }
    b->s.free = 1u;
    if (mp->used >= b->s.size) {
        mp->used -= b->s.size;
    } else {
        mp->used = 0u;
    }

    coalesce_all(mp);
}

size_t rm_mempool_used(const rm_mempool_t *mp)
{
    return mp->used;
}

size_t rm_mempool_high_water(const rm_mempool_t *mp)
{
    return mp->high_water;
}

size_t rm_mempool_max_free(const rm_mempool_t *mp)
{
    const rm_mp_block_t *b;
    size_t best = 0u;

    for (b = mp->first; b != NULL; b = b->s.next) {
        if ((b->s.free != 0u) && (b->s.size > best)) {
            best = b->s.size;
        }
    }
    return best;
}

void rm_mempool_reset(rm_mempool_t *mp)
{
    rm_mp_block_t *first = (rm_mp_block_t *)mp->arena;

    first->s.size = mp->arena_size - sizeof(rm_mp_block_t);
    first->s.next = NULL;
    first->s.free = 1u;
    mp->first = first;
    mp->used = 0u;
    mp->high_water = 0u;
}
