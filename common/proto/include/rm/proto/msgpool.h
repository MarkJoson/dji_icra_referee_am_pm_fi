#ifndef RM_PROTO_MSGPOOL_H
#define RM_PROTO_MSGPOOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/core/mempool.h"
#include "rm/proto/wire.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Protocol message object.  The object header precedes the payload, matching
 * the vendor allocation rule:
 *   AM/PM: block size = 0x2C + payload_len
 *   FI   : block size = 0x1C + payload_len
 * payload_len is limited to RM_PROTO_MAX_PAYLOAD (0x200).
 */
typedef struct rm_msg {
    struct rm_msg *next;
    uint32_t timestamp_ms;
    uint32_t token; /* transport completion tag, 0 when untagged */
    uint16_t seq;
    uint16_t len;
    uint8_t state;
    uint8_t flags;
    uint8_t reserved[2];
} rm_msg_t;

typedef struct rm_msgpool {
    rm_mempool_t mem;
    uint16_t hdr_size;
    uint16_t next_seq;
    uint32_t in_use;
} rm_msgpool_t;

/* hdr_size must be RM_MSG_HDR_SIZE_FI (0x1C) or RM_MSG_HDR_SIZE_AM/PM (0x2C). */
rm_proto_err_t rm_msgpool_init(rm_msgpool_t *pool, void *arena,
                               size_t arena_size, uint16_t hdr_size);

/* Returns 0, 0x0F when the pool is empty, 0x1C for bad args, 0x1F when the
 * payload exceeds 0x200.  The payload area starts at msg + pool->hdr_size. */
rm_proto_err_t rm_msgpool_alloc(rm_msgpool_t *pool, size_t payload_len,
                                rm_msg_t **out);
void rm_msgpool_free(rm_msgpool_t *pool, rm_msg_t *msg);

uint8_t *rm_msgpool_payload(const rm_msgpool_t *pool, rm_msg_t *msg);

/* Timestamp metadata used by the 2000 ms retransmit/bookkeeping timeout. */
void rm_msg_touch(rm_msg_t *msg, uint32_t now_ms);
bool rm_msg_expired(const rm_msg_t *msg, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_MSGPOOL_H */
