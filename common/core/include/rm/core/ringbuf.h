#ifndef RM_CORE_RINGBUF_H
#define RM_CORE_RINGBUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t head;
    size_t tail;
    size_t count;
} rm_ringbuf_t;

void rm_ringbuf_init(rm_ringbuf_t *rb, void *storage, size_t cap);
size_t rm_ringbuf_write(rm_ringbuf_t *rb, const void *src, size_t len);
size_t rm_ringbuf_read(rm_ringbuf_t *rb, void *dst, size_t len);
size_t rm_ringbuf_peek(const rm_ringbuf_t *rb, void *dst, size_t len);
size_t rm_ringbuf_count(const rm_ringbuf_t *rb);
size_t rm_ringbuf_space(const rm_ringbuf_t *rb);
bool rm_ringbuf_empty(const rm_ringbuf_t *rb);
bool rm_ringbuf_full(const rm_ringbuf_t *rb);
void rm_ringbuf_reset(rm_ringbuf_t *rb);

#ifdef __cplusplus
}
#endif

#endif /* RM_CORE_RINGBUF_H */
