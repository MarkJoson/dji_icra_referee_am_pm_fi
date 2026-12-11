#include "rm/proto/msgpool.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/types.h"

RM_STATIC_ASSERT(sizeof(rm_msg_t) <= RM_MSG_HDR_SIZE_FI,
                 "rm_msg_t must fit the FI 0x1C object header");

rm_proto_err_t rm_msgpool_init(rm_msgpool_t *pool, void *arena,
                               size_t arena_size, uint16_t hdr_size)
{
    rm_err_t rc;

    if ((pool == NULL) || (arena == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if ((hdr_size != RM_MSG_HDR_SIZE_FI) && (hdr_size != RM_MSG_HDR_SIZE_AM)) {
        return RM_PROTO_ERR_INVALID;
    }
    rc = rm_mempool_init(&pool->mem, arena, arena_size);
    if (rc != RM_OK) {
        return RM_PROTO_ERR_INVALID;
    }
    pool->hdr_size = hdr_size;
    pool->next_seq = 0u;
    pool->in_use = 0u;
    return RM_PROTO_OK;
}

rm_proto_err_t rm_msgpool_alloc(rm_msgpool_t *pool, size_t payload_len,
                                rm_msg_t **out)
{
    void *block;
    rm_msg_t *msg;
    size_t block_len;

    if ((pool == NULL) || (out == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if (payload_len > (size_t)RM_PROTO_MAX_PAYLOAD) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    block_len = (size_t)pool->hdr_size + payload_len;
    block = rm_mempool_alloc(&pool->mem, block_len);
    if (block == NULL) {
        return RM_PROTO_ERR_POOL_EMPTY;
    }

    msg = (rm_msg_t *)block;
    memset(msg, 0, sizeof(*msg));
    msg->next = NULL;
    msg->timestamp_ms = 0u;
    pool->next_seq = (uint16_t)(pool->next_seq + 1u);
    msg->seq = pool->next_seq;
    msg->len = (uint16_t)payload_len;
    msg->state = 0u;
    msg->flags = 0u;
    ++pool->in_use;
    *out = msg;
    return RM_PROTO_OK;
}

void rm_msgpool_free(rm_msgpool_t *pool, rm_msg_t *msg)
{
    if ((pool == NULL) || (msg == NULL)) {
        return;
    }
    if (pool->in_use > 0u) {
        --pool->in_use;
    }
    rm_mempool_free(&pool->mem, msg);
}

uint8_t *rm_msgpool_payload(const rm_msgpool_t *pool, rm_msg_t *msg)
{
    if ((pool == NULL) || (msg == NULL)) {
        return NULL;
    }
    return (uint8_t *)msg + pool->hdr_size;
}

void rm_msg_touch(rm_msg_t *msg, uint32_t now_ms)
{
    if (msg != NULL) {
        msg->timestamp_ms = now_ms;
    }
}

bool rm_msg_expired(const rm_msg_t *msg, uint32_t now_ms)
{
    if (msg == NULL) {
        return true;
    }
    return (uint32_t)(now_ms - msg->timestamp_ms) >=
           (uint32_t)RM_PROTO_MSG_TIMEOUT_MS;
}
