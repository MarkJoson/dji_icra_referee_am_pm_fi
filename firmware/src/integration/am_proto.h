#ifndef RM_INTEGRATION_AM_PROTO_H
#define RM_INTEGRATION_AM_PROTO_H

#include <stddef.h>

#include "am/am_commands.h"
#include "rm/proto/dispatch.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bind the AM command table into the shared protocol dispatcher.  The table
 * is filled once from am_cmd_table; the same am_commands_ctx_t* is passed to
 * rm_dispatch_invoke as the context. */
void am_proto_bind(am_commands_ctx_t *ctx);
const rm_cmd_entry_t *am_proto_table(size_t *count);
void *am_proto_ctx(void);

#ifdef __cplusplus
}
#endif

#endif /* RM_INTEGRATION_AM_PROTO_H */
