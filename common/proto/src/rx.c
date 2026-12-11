#include "rm/proto/rx.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "rm/proto/protocol_constants.h"

static size_t a_payload_off(const rm_wire_profile_t *p)
{
    return (size_t)p->a_base + (size_t)p->a_payload_off;
}

static void rx_drop(rm_proto_rx_t *rx, size_t n)
{
    if (n >= rx->len) {
        rx->len = 0u;
    } else {
        memmove(rx->buf, &rx->buf[n], rx->len - n);
        rx->len -= n;
    }
}

static void rx_emit(rm_proto_rx_t *rx)
{
    ++rx->delivered;
    if (rx->cb != NULL) {
        rx->cb(rx->cb_ctx, &rx->frame);
    }
}

static void rx_process(rm_proto_rx_t *rx)
{
    for (;;) {
        size_t i;
        size_t need_a;
        size_t need_b;
        size_t consumed = 0u;
        uint16_t word;
        uint16_t payload_len;
        uint16_t nibble;
        rm_proto_err_t rc;

        if (rx->len == 0u) {
            return;
        }
        i = 0u;
        while ((i < rx->len) && (rx->buf[i] != RM_PROTO_SOF)) {
            ++i;
        }
        if (i > 0u) {
            rx->dropped += (uint32_t)i;
            rx_drop(rx, i);
        }
        if (rx->len < 3u) {
            return;
        }

        word = rm_get_le16(&rx->buf[1]);
        payload_len = (uint16_t)(word & RM_LEN_WORD_LENGTH_MASK);
        nibble = (uint16_t)(word >> RM_LEN_WORD_FLAGS_SHIFT);
        if (payload_len > rx->profile->max_frame_len) {
            ++rx->errors;
            ++rx->dropped;
            rx_drop(rx, 1u);
            continue;
        }
        need_a = a_payload_off(rx->profile) + (size_t)payload_len + 2u;
        need_b = (size_t)rx->profile->b_payload_off + (size_t)payload_len + 2u;

        if ((nibble == 1u) && (rx->len >= 4u) &&
            !rm_crc8_verify(rx->buf, 4u)) {
            ++rx->errors;
            ++rx->dropped;
            rx_drop(rx, 1u);
            continue;
        }
        if (rx->route_wire != NULL && nibble <= 1u) {
            size_t need = nibble == 1u ? need_b : need_a;
            size_t header = nibble == 1u ? 4u :
                a_payload_off(rx->profile);
            if (rx->len >= need && rm_crc8_verify(rx->buf, header) &&
                rm_crc16_verify(rx->buf, need) &&
                !rx->route_wire(rx->cb_ctx, rx->buf, need)) {
                rx_drop(rx, need);
                continue;
            }
        }
        if (nibble == 1u) {
            if (rx->len < need_b) {
                return;
            }
            rc = rm_frame_parse(rx->profile, rx->buf, rx->len, &rx->frame,
                                &consumed);
            if ((rc == RM_PROTO_OK) && (consumed > 0u)) {
                rx_emit(rx);
                rx_drop(rx, consumed);
                continue;
            }
            ++rx->errors;
            ++rx->dropped;
            rx_drop(rx, 1u);
            continue;
        }
        if (nibble != 0u) {
            ++rx->errors;
            ++rx->dropped;
            rx_drop(rx, 1u);
            continue;
        }

        if (rx->len < need_a) {
            return;
        }
        rc = rm_frame_parse(rx->profile, rx->buf, rx->len, &rx->frame,
                            &consumed);
        if ((rc == RM_PROTO_OK) && (consumed > 0u)) {
            rx_emit(rx);
            rx_drop(rx, consumed);
            continue;
        }
        if (rx->len < need_b) {
            /* Could be a vendor capture whose B body carries a zero type
             * nibble; wait for the extra header byte before giving up. */
            return;
        }
        ++rx->errors;
        ++rx->dropped;
        rx_drop(rx, 1u);
    }
}

rm_proto_err_t rm_proto_rx_init(rm_proto_rx_t *rx,
                                const rm_wire_profile_t *profile,
                                rm_proto_rx_cb_t cb, void *cb_ctx)
{
    if ((rx == NULL) || (profile == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    memset(rx, 0, sizeof(*rx));
    rx->profile = profile;
    rx->cb = cb;
    rx->cb_ctx = cb_ctx;
    return RM_PROTO_OK;
}

rm_proto_err_t rm_proto_rx_feed(rm_proto_rx_t *rx, const uint8_t *data,
                                size_t len)
{
    if ((rx == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_PROTO_ERR_INVALID;
    }
    while (len > 0u) {
        size_t space = sizeof(rx->buf) - rx->len;
        size_t n;

        if (space == 0u) {
            rx_process(rx);
            space = sizeof(rx->buf) - rx->len;
            if (space == 0u) {
                ++rx->errors;
                ++rx->dropped;
                rx_drop(rx, 1u);
                space = sizeof(rx->buf) - rx->len;
            }
        }
        n = (len < space) ? len : space;
        memcpy(&rx->buf[rx->len], data, n);
        rx->len += n;
        data += n;
        len -= n;
        rx_process(rx);
    }
    return RM_PROTO_OK;
}

void rm_proto_rx_reset(rm_proto_rx_t *rx)
{
    if (rx == NULL) {
        return;
    }
    rx->len = 0u;
    rx->delivered = 0u;
    rx->dropped = 0u;
    rx->errors = 0u;
    memset(rx->buf, 0, sizeof(rx->buf));
    memset(&rx->frame, 0, sizeof(rx->frame));
}
