#include "pm/pm_a5.h"

#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"

void pm_a5_parser_init(pm_a5_parser_t *parser)
{
    if (parser == NULL) {
        return;
    }
    (void)memset(parser, 0, sizeof(*parser));
    parser->crc16_seed = (uint16_t)PM_A5_CRC16_SEED;
}

void pm_a5_parser_set_crc16_seed(pm_a5_parser_t *parser, uint16_t seed)
{
    if (parser != NULL) {
        parser->crc16_seed = seed;
    }
}

static void pm_a5_parser_reset(pm_a5_parser_t *parser)
{
    parser->count = 0u;
    parser->payload_len = 0u;
    parser->state = 0u;
}

int pm_a5_parse_byte(pm_a5_parser_t *parser, uint8_t byte, pm_a5_frame_t *out)
{
    uint16_t total;

    if (parser == NULL) {
        return PM_A5_PARSE_ERROR;
    }
    if (parser->count >= sizeof(parser->buf)) {
        pm_a5_parser_reset(parser);
    }
    switch (parser->state) {
    case 0u:
        if (byte == PM_A5_SOF) {
            parser->buf[0] = byte;
            parser->count = 1u;
            parser->state = 1u;
        }
        break;
    case 1u:
        parser->buf[parser->count++] = byte;
        parser->state = 2u;
        break;
    case 2u:
        parser->buf[parser->count++] = byte;
        parser->payload_len = rm_get_le16(&parser->buf[1]);
        if (parser->payload_len <= PM_A5_MAX_PAYLOAD) {
            parser->state = 3u;
        } else {
            pm_a5_parser_reset(parser);
            return PM_A5_PARSE_ERROR;
        }
        break;
    case 3u:
        parser->buf[parser->count++] = byte;
        if (parser->count == PM_A5_HEADER_LEN) {
            uint8_t crc = rm_crc8_calc(parser->buf, PM_A5_HEADER_LEN - 1u,
                                       (uint8_t)PM_A5_CRC8_SEED);
            if (crc != parser->buf[PM_A5_HEADER_LEN - 1u]) {
                pm_a5_parser_reset(parser);
                return PM_A5_PARSE_ERROR;
            }
            parser->seq = parser->buf[3];
            parser->state = 4u;
        }
        break;
    case 4u:
        parser->buf[parser->count++] = byte;
        total = (uint16_t)(parser->payload_len + PM_A5_OVERHEAD);
        if (parser->count >= total) {
            uint16_t crc = rm_crc16_calc(parser->buf, (size_t)total - 2u,
                                         parser->crc16_seed);
            if ((parser->buf[total - 2u] != (uint8_t)(crc & 0xFFu)) ||
                (parser->buf[total - 1u] != (uint8_t)(crc >> 8))) {
                pm_a5_parser_reset(parser);
                return PM_A5_PARSE_ERROR;
            }
            if (out != NULL) {
                out->id = rm_get_le16(&parser->buf[5]);
                out->payload = &parser->buf[7];
                out->len = parser->payload_len;
            }
            pm_a5_parser_reset(parser);
            return PM_A5_COMPLETE;
        }
        break;
    default:
        pm_a5_parser_reset(parser);
        return PM_A5_PARSE_ERROR;
    }
    return PM_A5_NEED_MORE;
}

size_t pm_a5_encode(uint8_t *out, size_t cap, uint16_t id, const uint8_t *payload,
                    size_t len, uint8_t seq)
{
    size_t total;
    uint8_t crc8;
    uint16_t crc16;

    if ((out == NULL) || (len > PM_A5_MAX_PAYLOAD) ||
        ((payload == NULL) && (len != 0u))) {
        return 0u;
    }
    total = len + PM_A5_OVERHEAD;
    if (cap < total) {
        return 0u;
    }
    out[0] = PM_A5_SOF;
    rm_put_le16(&out[1], (uint16_t)len);
    out[3] = seq;
    crc8 = rm_crc8_calc(out, 4u, (uint8_t)PM_A5_CRC8_SEED);
    out[4] = crc8;
    rm_put_le16(&out[5], id);
    if (len != 0u) {
        (void)memcpy(&out[7], payload, len);
    }
    crc16 = rm_crc16_calc(out, len + 7u, (uint16_t)PM_A5_CRC16_SEED);
    rm_put_le16(&out[len + 7u], crc16);
    return total;
}

rm_err_t pm_a5_send(const pm_hal_t *hal, uint16_t id, const uint8_t *payload,
                    size_t len, uint8_t seq)
{
    uint8_t frame[PM_A5_MAX_FRAME];
    size_t total;

    total = pm_a5_encode(frame, sizeof(frame), id, payload, len, seq);
    if (total == 0u) {
        return RM_ERR_LEN;
    }
    return pm_hal_can_ext_send(hal, frame, total);
}
