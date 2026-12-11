#ifndef RM_PROTO_ROUTER_H
#define RM_PROTO_ROUTER_H

#include <stdbool.h>
#include <stdint.h>

#include "rm/proto/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rm_local_addr {
    uint8_t type;
    uint8_t id;
} rm_local_addr_t;

/*
 * Vendor receive filter (AM 0800ce0c, FI 08007298, PM 0802c366):
 *   type : receiver.type == 0xFF (broadcast) or == local.type
 *   id   : receiver.id high 3 bits == 7 or == local.id high 3 bits
 *          AND receiver.id low 5 bits == 0x1F or == local.id low 5 bits
 */
bool rm_router_accept(const rm_local_addr_t *local, const rm_addr_t *receiver);
bool rm_router_accept_frame(const rm_local_addr_t *local,
                            const rm_frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_ROUTER_H */
