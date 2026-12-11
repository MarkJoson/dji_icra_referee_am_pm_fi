#ifndef PM_A5_H
#define PM_A5_H

#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PM CAN extension frame:
 *   [0]    0xA5
 *   [1..2] payload length, little-endian, < 0x77
 *   [3]    sequence
 *   [4]    CRC8 (seed 0xFF) over bytes 0..3
 *   [5..6] id, little-endian
 *   [7..]  payload
 *   [..]   CRC16 (seed 0xFFFF) over bytes 0..(7+len-1), little-endian
 * Total length = payload length + 9.
 */
#define PM_A5_HEADER_LEN 5u
#define PM_A5_TRAILER_LEN 2u
#define PM_A5_OVERHEAD (PM_A5_HEADER_LEN + 1u + PM_A5_TRAILER_LEN + 1u)
#define PM_A5_MAX_PAYLOAD 0x76u
#define PM_A5_MAX_FRAME (PM_A5_MAX_PAYLOAD + 9u)
#define PM_A5_CRC8_SEED 0xFFu
#define PM_A5_CRC16_SEED 0xFFFFu

#define PM_A5_NEED_MORE 0
#define PM_A5_COMPLETE 1
#define PM_A5_PARSE_ERROR (-1)

/* The 0xA5 delimiter byte of the extension frame. */
#define PM_A5_SOF 0xA5u
/* A5 sub-id: CAN motor feedback forwarded by the manager. */
#define PM_A5_ID_CAN_FEEDBACK 0x0202u

typedef struct pm_a5_frame {
    uint16_t id;
    const uint8_t *payload;
    size_t len;
} pm_a5_frame_t;

typedef struct pm_a5_parser {
    uint8_t buf[PM_A5_MAX_FRAME];
    uint16_t count;
    uint16_t payload_len;
    uint16_t crc16_seed;
    uint8_t state;
    uint8_t seq;
} pm_a5_parser_t;

void pm_a5_parser_init(pm_a5_parser_t *parser);
void pm_a5_parser_set_crc16_seed(pm_a5_parser_t *parser, uint16_t seed);
int pm_a5_parse_byte(pm_a5_parser_t *parser, uint8_t byte, pm_a5_frame_t *out);

size_t pm_a5_encode(uint8_t *out, size_t cap, uint16_t id, const uint8_t *payload,
                    size_t len, uint8_t seq);
rm_err_t pm_a5_send(const pm_hal_t *hal, uint16_t id, const uint8_t *payload,
                    size_t len, uint8_t seq);

#ifdef __cplusplus
}
#endif

#endif /* PM_A5_H */
