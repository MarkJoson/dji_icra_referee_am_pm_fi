#include "rm/proto/router.h"

#include <stdbool.h>
#include <stdint.h>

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
    type_ok = (receiver->type == 0xFFu) || (receiver->type == local->type);
    recv_hi = (uint8_t)(receiver->id >> 5);
    recv_lo = (uint8_t)(receiver->id & 0x1Fu);
    hi_ok = (recv_hi == 0x07u) ||
            (recv_hi == (uint8_t)(local->id >> 5));
    lo_ok = (recv_lo == 0x1Fu) ||
            (recv_lo == (uint8_t)(local->id & 0x1Fu));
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
