#ifndef FI_RFID_H
#define FI_RFID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_RFID_UID_LEN 8u          /* 6-byte UID + CRC16 (see 0x1605 path) */
#define FI_RFID_UID_SLOTS 32u       /* reference table at 0x200001CC */
#define FI_RFID_RESPONSE_MAX 32u

#define FI_RFID_POLL_PERIOD_MS 10u
#define FI_RFID_REINIT_PERIOD_MS 1000u
#define FI_RFID_WRITE_RETRY_MS 50u
#define FI_RFID_WRITE_ATTEMPTS 16u  /* initial attempt + 15 retries */
#define FI_RFID_READ_ATTEMPTS 16u

/* Status byte returned by the front-end (reference IRQ status bits). */
#define FI_RFID_STATUS_DONE 0x80u
#define FI_RFID_STATUS_RESPONSE 0x40u
#define FI_RFID_STATUS_COLLISION 0x02u
#define FI_RFID_STATUS_ERROR 0x01u

/* Command opcodes: wire byte is 0x80 | (opcode & 0x1F). */
#define FI_RFID_CMD_RESET 0x03u
#define FI_RFID_CMD_START 0x00u

/*
 * Register layer of the unknown RFID front-end.
 *
 * The reference wire sequences are kept in the default implementation:
 *   read reg    : 0x40|reg, dummy, 0x00, data
 *   write reg   : reg, dummy, value, dummy
 *   burst read  : 0x60|reg, dummy, 0x00..., data...
 *   command     : 0x80|cmd, dummy
 *   UID streams : 8F 91 3D ... (see fi_rfid.c)
 */
typedef struct fi_rfid_chip_ops {
    void *ctx;
    rm_err_t (*reset)(void *ctx);
    rm_err_t (*read_reg)(void *ctx, uint8_t reg, uint8_t *value);
    rm_err_t (*write_reg)(void *ctx, uint8_t reg, uint8_t value);
    rm_err_t (*burst_read)(void *ctx, uint8_t reg, uint8_t *dst, size_t len);
    rm_err_t (*command)(void *ctx, uint8_t cmd);
    rm_err_t (*send_stream)(void *ctx, const uint8_t *buf, size_t len);
    /* Polls status register 1 until a terminal bit (0x40/0x02/0x01/0x80)
     * appears or timeout_ms elapses. */
    rm_err_t (*wait_status)(void *ctx, uint32_t timeout_ms, uint8_t *status);
} fi_rfid_chip_ops_t;

typedef struct {
    fi_rfid_chip_ops_t ops;
    const fi_hal_t *hal;
} fi_rfid_default_ops_t;

void fi_rfid_default_ops_init(fi_rfid_default_ops_t *ops,
                              const fi_hal_t *hal);

typedef struct {
    const fi_hal_t *hal;
    const fi_rfid_chip_ops_t *ops;

    bool ready;
    bool irq_seen;
    bool init_scheduled;
    uint32_t last_poll_ms;
    uint32_t last_irq_ms;
    uint32_t next_init_ms;

    /* Card table addressed by the two 4-byte write-block transactions. */
    uint8_t uid_table[FI_RFID_UID_SLOTS][FI_RFID_UID_LEN];
    uint8_t uid_count;

    /* UIDs discovered by the last 10 ms inventory poll. */
    uint8_t polled[4][FI_RFID_UID_LEN];
    uint8_t polled_count;
} fi_rfid_t;

rm_err_t fi_rfid_init(fi_rfid_t *rfid, const fi_hal_t *hal,
                      const fi_rfid_chip_ops_t *ops);

/* Chip reset sequence: reset pulse, commands 3/0, reg 0x18 clear, reg 9,
 * reg 0x0D |= 0xDF, reg 0, reg 0x0B, reg 0x14, readiness poll on reg 1. */
rm_err_t fi_rfid_chip_init(fi_rfid_t *rfid);

/* 10 ms poll + 1000 ms inactivity re-init.  now_ms is caller supplied. */
rm_err_t fi_rfid_tick(fi_rfid_t *rfid, uint32_t now_ms);

/* Card/IRQ activity resets the 1000 ms re-init watchdog. */
void fi_rfid_notify_irq(fi_rfid_t *rfid, uint32_t now_ms);

/* Copies and consumes UIDs discovered by fi_rfid_tick(). */
size_t fi_rfid_take_polled(fi_rfid_t *rfid,
                           uint8_t out[][FI_RFID_UID_LEN], size_t max);

/* Seeds a card-table slot (normally filled by inventory polling). */
rm_err_t fi_rfid_uid_table_put(fi_rfid_t *rfid, uint8_t slot,
                               const uint8_t uid[FI_RFID_UID_LEN]);

/* UID records carry a CRC16 over the first six bytes at bytes 6..7. */
bool fi_rfid_uid_crc_valid(const uint8_t uid[FI_RFID_UID_LEN]);

/* Reads the 8-byte record of a previously inventoried slot. */
rm_err_t fi_rfid_read_uid(fi_rfid_t *rfid, uint8_t slot,
                          uint8_t out[FI_RFID_UID_LEN]);

/* Writes one 4-byte half of a card block.  half must be 0 or 1.
 * Stream: 8F 91 3D 00 F0 62 21 <8B UID> <half> <4B data>.
 * Retries at most 15 times, 50 ms apart (16 attempts total). */
rm_err_t fi_rfid_write_block(fi_rfid_t *rfid, uint8_t slot, uint8_t half,
                             const uint8_t data[4]);

/* Validates the record CRC16, writes both halves and reads the record back. */
rm_err_t fi_rfid_write_record(fi_rfid_t *rfid, uint8_t slot,
                              const uint8_t uid[FI_RFID_UID_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* FI_RFID_H */
