#ifndef RM_INTEGRATION_FI_PROTO_H
#define RM_INTEGRATION_FI_PROTO_H

#include <stddef.h>

#include "fi/fi_commands.h"
#include "rm/proto/dispatch.h"

#ifdef __cplusplus
extern "C" {
#endif

void fi_proto_bind(fi_commands_t *ctx);
const rm_cmd_entry_t *fi_proto_table(size_t *count);
void *fi_proto_ctx(void);

#ifdef __cplusplus
}
#endif

#endif /* RM_INTEGRATION_FI_PROTO_H */
