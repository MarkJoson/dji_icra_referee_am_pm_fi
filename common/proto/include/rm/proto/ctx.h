#ifndef RM_PROTO_CTX_H
#define RM_PROTO_CTX_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/dispatch.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/router.h"
#include "rm/proto/rx.h"
#include "rm/proto/transport.h"
#include "rm/proto/wire.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Minimal shared protocol context (vendor 0800c02c / 0800c98c / 08005f2a):
 * local address, message pool, streaming RX state, transport and command
 * table.  Module code owns the storage and fills the optional members.
 */
typedef struct rm_proto_ctx {
    const rm_wire_profile_t *profile;
    rm_local_addr_t local;
    rm_msgpool_t *pool;
    rm_proto_rx_t *rx;
    rm_transport_t *transport;
    const rm_cmd_entry_t *cmds;
    size_t cmd_count;
} rm_proto_ctx_t;

rm_proto_err_t rm_proto_ctx_init(rm_proto_ctx_t *ctx,
                                 const rm_wire_profile_t *profile,
                                 const rm_local_addr_t *local,
                                 rm_msgpool_t *pool, rm_proto_rx_t *rx,
                                 rm_transport_t *transport,
                                 const rm_cmd_entry_t *cmds,
                                 size_t cmd_count);

/* Vendor release semantics: drop all runtime references. */
void rm_proto_ctx_reset(rm_proto_ctx_t *ctx);

/* Reply-context helpers.  from_frame uses the frame sender address; from_msg
 * treats the first two payload bytes as a (type,id) peer address, matching the
 * vendor reply-context construction from message bytes +8/+9. */
rm_proto_err_t rm_proto_ctx_from_frame(rm_proto_ctx_t *ctx,
                                       const rm_frame_t *frame);
rm_proto_err_t rm_proto_ctx_from_msg(rm_proto_ctx_t *ctx,
                                     const rm_msg_t *msg);

/* Address filter (reject -> 0x0C), consume ACK responses, then command
 * dispatch (0x10 no handler,
 * 0x1C bad payload length).  handler_ctx is passed through to the handler. */
rm_proto_err_t rm_proto_ctx_handle(rm_proto_ctx_t *ctx,
                                   const rm_frame_t *frame,
                                   void *handler_ctx);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_CTX_H */
