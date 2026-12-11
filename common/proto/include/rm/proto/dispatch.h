#ifndef RM_PROTO_DISPATCH_H
#define RM_PROTO_DISPATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/proto/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Command-entry flags (metadata; handlers may consult them). */
#define RM_CMD_FLAG_NONE 0x00u
#define RM_CMD_FLAG_ACK 0x01u
#define RM_CMD_FLAG_CRYPT 0x02u
#define RM_CMD_FLAG_FACTORY 0x04u

/*
 * Handler: `ctx` is the module's own context (kept void* so the shared codec
 * does not depend on a module context type).  Return RM_PROTO_OK or a
 * positive RM_PROTO_ERR_* code.
 */
typedef int (*rm_cmd_handler_t)(void *ctx, const rm_frame_t *frame);

/*
 * One entry per command.  Tables are static `const` data owned by modules and
 * MUST be sorted by ascending cmd_id; the shared dispatcher binary-searches.
 * min_len/max_len bound the payload length (inclusive).
 */
typedef struct rm_cmd_entry {
    uint16_t cmd_id;
    uint16_t min_len;
    uint16_t max_len;
    rm_cmd_handler_t handler;
    uint8_t flags;
} rm_cmd_entry_t;

const rm_cmd_entry_t *rm_dispatch_find(const rm_cmd_entry_t *table,
                                       size_t count, uint16_t cmd_id);

/* Find + length check + call.  Errors: 0x10 no handler, 0x1C invalid frame or
 * payload length outside [min_len, max_len]. */
rm_proto_err_t rm_dispatch_invoke(const rm_cmd_entry_t *table, size_t count,
                                  void *ctx, const rm_frame_t *frame);

/* True when cmd_id strictly increases and no handler is NULL. */
bool rm_dispatch_table_is_sorted(const rm_cmd_entry_t *table, size_t count);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_DISPATCH_H */
