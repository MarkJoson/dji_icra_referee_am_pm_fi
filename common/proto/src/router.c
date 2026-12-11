#include "rm/proto/router.h"

#include <stdbool.h>
#include <stdint.h>

#include "rm/proto/protocol_constants.h"

bool rm_router_accept(const rm_local_addr_t *local, const rm_addr_t *receiver)
{
    uint8_t recv_hi;
    uint8_t recv_lo;
    bool type_ok;
    bool hi_ok;
    bool lo_ok;

    if ((local == NULL) || (receiver == NULL)) {
        return false;
    }
    type_ok = (receiver->type == RM_ADDR_BROADCAST) ||
              (receiver->type == local->type);
    recv_hi = (uint8_t)(receiver->id >> RM_ADDR_HI_SHIFT);
    recv_lo = (uint8_t)(receiver->id & RM_ADDR_ID_MASK);
    hi_ok = (recv_hi == RM_ADDR_HI_WILDCARD) ||
            (recv_hi == (uint8_t)(local->id >> RM_ADDR_HI_SHIFT));
    lo_ok = (recv_lo == RM_ADDR_ID_WILDCARD) ||
            (recv_lo == (uint8_t)(local->id & RM_ADDR_ID_MASK));
    return type_ok && hi_ok && lo_ok;
}

bool rm_router_accept_frame(const rm_local_addr_t *local,
                            const rm_frame_t *frame)
{
    if (frame == NULL) {
        return false;
    }
    return rm_router_accept(local, &frame->receiver);
}
