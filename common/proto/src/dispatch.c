#include "rm/proto/dispatch.h"

#include <stddef.h>
#include <stdint.h>

const rm_cmd_entry_t *rm_dispatch_find(const rm_cmd_entry_t *table,
                                       size_t count, uint16_t cmd_id)
{
    size_t lo = 0u;
    size_t hi = count;

    if ((table == NULL) || (count == 0u)) {
        return NULL;
    }
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);

        if (table[mid].cmd_id == cmd_id) {
            return &table[mid];
        }
        if (table[mid].cmd_id < cmd_id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

rm_proto_err_t rm_dispatch_invoke(const rm_cmd_entry_t *table, size_t count,
                                  void *ctx, const rm_frame_t *frame)
{
    const rm_cmd_entry_t *entry;

    if (frame == NULL) {
        return RM_PROTO_ERR_INVALID;
    }
    entry = rm_dispatch_find(table, count, frame->cmd);
    if (entry == NULL) {
        return RM_PROTO_ERR_NO_HANDLER;
    }
    if (entry->handler == NULL) {
        return RM_PROTO_ERR_NO_HANDLER;
    }
    if ((frame->payload_len < entry->min_len) ||
        (frame->payload_len > entry->max_len)) {
        return RM_PROTO_ERR_INVALID;
    }
    return (rm_proto_err_t)entry->handler(ctx, frame);
}

bool rm_dispatch_table_is_sorted(const rm_cmd_entry_t *table, size_t count)
{
    size_t i;

    if (table == NULL) {
        return count == 0u;
    }
    for (i = 0u; i < count; ++i) {
        if (table[i].handler == NULL) {
            return false;
        }
        if ((i > 0u) && (table[i - 1u].cmd_id >= table[i].cmd_id)) {
            return false;
        }
    }
    return true;
}
