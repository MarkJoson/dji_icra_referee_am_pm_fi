#include "rm/proto/ctx.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

rm_proto_err_t rm_proto_ctx_init(rm_proto_ctx_t *ctx,
                                 const rm_wire_profile_t *profile,
                                 const rm_local_addr_t *local,
                                 rm_msgpool_t *pool, rm_proto_rx_t *rx,
                                 rm_transport_t *transport,
                                 const rm_cmd_entry_t *cmds,
                                 size_t cmd_count)
{
    if ((ctx == NULL) || (profile == NULL) || (local == NULL) ||
        (pool == NULL) || (transport == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if ((cmds == NULL) && (cmd_count != 0u)) {
        return RM_PROTO_ERR_INVALID;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->profile = profile;
    ctx->local = *local;
    ctx->pool = pool;
    ctx->rx = rx;
    ctx->transport = transport;
    ctx->cmds = cmds;
    ctx->cmd_count = cmd_count;
    return RM_PROTO_OK;
}

void rm_proto_ctx_reset(rm_proto_ctx_t *ctx)
{
    if (ctx != NULL) {
        memset(ctx, 0, sizeof(*ctx));
    }
}

rm_proto_err_t rm_proto_ctx_from_frame(rm_proto_ctx_t *ctx,
                                       const rm_frame_t *frame)
{
    if ((ctx == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    ctx->local.type = frame->sender.type;
    ctx->local.id = frame->sender.id;
    return RM_PROTO_OK;
}

rm_proto_err_t rm_proto_ctx_from_msg(rm_proto_ctx_t *ctx,
                                     const rm_msg_t *msg)
{
    const uint8_t *payload;

    if ((ctx == NULL) || (msg == NULL) || (ctx->pool == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if (msg->len < 2u) {
        return RM_PROTO_ERR_INVALID;
    }
    payload = (const uint8_t *)msg + ctx->pool->hdr_size;
    if (payload == NULL) {
        return RM_PROTO_ERR_INVALID;
    }
    ctx->local.type = payload[0];
    ctx->local.id = payload[1];
    return RM_PROTO_OK;
}

rm_proto_err_t rm_proto_ctx_handle(rm_proto_ctx_t *ctx,
                                   const rm_frame_t *frame,
                                   void *handler_ctx)
{
    if ((ctx == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if (!rm_router_accept_frame(&ctx->local, frame)) {
        return RM_PROTO_ERR_ADDR_FILTER;
    }
    if ((frame->flags & RM_FRAME_ACK_RESP) != 0u) {
        return frame->payload_len == RM_FRAME_ACK_PAYLOAD_LEN
                   ? RM_PROTO_OK : RM_PROTO_ERR_INVALID;
    }
    if (ctx->cmds == NULL) {
        return RM_PROTO_ERR_NO_HANDLER;
    }
    return rm_dispatch_invoke(ctx->cmds, ctx->cmd_count, handler_ctx, frame);
}
