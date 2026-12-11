#include "rm/core/ringbuf.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void rm_ringbuf_init(rm_ringbuf_t *rb, void *storage, size_t cap)
{
    rb->buf = (uint8_t *)storage;
    rb->cap = cap;
    rb->head = 0u;
    rb->tail = 0u;
    rb->count = 0u;
}

size_t rm_ringbuf_count(const rm_ringbuf_t *rb)
{
    return rb->count;
}

size_t rm_ringbuf_space(const rm_ringbuf_t *rb)
{
    return rb->cap - rb->count;
}

bool rm_ringbuf_empty(const rm_ringbuf_t *rb)
{
    return rb->count == 0u;
}

bool rm_ringbuf_full(const rm_ringbuf_t *rb)
{
    return rb->count == rb->cap;
}

size_t rm_ringbuf_write(rm_ringbuf_t *rb, const void *src, size_t len)
{
    const uint8_t *p = (const uint8_t *)src;
    size_t written = 0u;

    while (written < len) {
        size_t space = rm_ringbuf_space(rb);
        size_t chunk;
        size_t contiguous;

        if (space == 0u) {
            break;
        }
        chunk = len - written;
        if (chunk > space) {
            chunk = space;
        }
        contiguous = rb->cap - rb->head;
        if (chunk > contiguous) {
            chunk = contiguous;
        }
        memcpy(&rb->buf[rb->head], &p[written], chunk);
        rb->head = (rb->head + chunk) % rb->cap;
        rb->count += chunk;
        written += chunk;
    }
    return written;
}

size_t rm_ringbuf_peek(const rm_ringbuf_t *rb, void *dst, size_t len)
{
    uint8_t *out = (uint8_t *)dst;
    size_t tail = rb->tail;
    size_t available = rm_ringbuf_count(rb);
    size_t read = 0u;

    if (len > available) {
        len = available;
    }
    while (read < len) {
        size_t chunk = len - read;
        size_t contiguous = rb->cap - tail;

        if (chunk > contiguous) {
            chunk = contiguous;
        }
        memcpy(&out[read], &rb->buf[tail], chunk);
        tail = (tail + chunk) % rb->cap;
        read += chunk;
    }
    return read;
}

size_t rm_ringbuf_read(rm_ringbuf_t *rb, void *dst, size_t len)
{
    size_t read = rm_ringbuf_peek(rb, dst, len);

    rb->tail = (rb->tail + read) % rb->cap;
    rb->count -= read;
    return read;
}

void rm_ringbuf_reset(rm_ringbuf_t *rb)
{
    rb->head = 0u;
    rb->tail = 0u;
    rb->count = 0u;
}
