#ifndef FI_DESCRIPTOR_H
#define FI_DESCRIPTOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* External memory contract (docs/ARCHITECTURE.md section 2.2). */
#define FI_DESC_FLASH_ADDR 0x08003800u
#define FI_DESC_CFG_ADDR 0x08003C00u
#define FI_DESC_DEVICE_UID_ADDR 0x1FFFF7ACu

#define FI_DESC_MAGIC 0x5DFF09E4u
#define FI_DESC_READ_LEN 0x1Fu      /* startup read: 31 bytes */
#define FI_DESC_WRITE_WORDS 0x1Fu   /* save: 31 words = 124 bytes */
#define FI_DESC_WRITE_LEN (FI_DESC_WRITE_WORDS * 4u)
#define FI_DESC_TOTAL_LEN FI_DESC_WRITE_LEN
/* Format tag in the spare tail of the same 1 KiB page.  It is programmed
 * after the commit copies and immediately before the block magic, so a
 * partial erase that spares the last-written magic word normally spares
 * this tag too.  A tagged page must still have at least one intact commit
 * copy; legacy pages (no tag) remain readable without one. */
#define FI_DESC_FORMAT_OFF 0xE0u
#define FI_DESC_FORMAT_MAGIC 0x324C4946u /* "FIL2" little endian */
#define FI_DESC_BLOCK_LEN 0x15u     /* 0x31/0x32/0x33 payload */
#define FI_DESC_INFO_LEN 0x18u      /* 0x80 reply payload */
#define FI_DESC_REPORT_FLAGS_OFF 0x03u /* 0x1600 B-frame flags (initial 2) */
#define FI_DESC_FIELD_OFF 0x08u    /* sanitised configuration field */
#define FI_DESC_FIELD_MAX 0x0Eu    /* values above this reset to 0 */
#define FI_DESC_MODE_OFF 0x09u     /* operating mode (1 or 2) */
#define FI_DESC_BLOCK_OFF 0x0Au
#define FI_DESC_STATUS_OFF 0x0Eu
#define FI_DESC_BACKUP_OFF 0x1Fu
#define FI_DESC_UID_OFF 0x27u
#define FI_DESC_UID_LEN 12u
#define FI_CFG_LEN 0x28u

/* Runtime 0x1606/0x1605 request fields; never written to flash. */
#define FI_DESC_REQ_SENDER_TYPE_OFF 0x00u
#define FI_DESC_REQ_SENDER_HI_OFF 0x01u
#define FI_DESC_REQ_SENDER_LO_OFF 0x02u
#define FI_DESC_REQ_BLOCK_OFF 0x03u
#define FI_DESC_REQ_HALF_OFF 0x04u
#define FI_DESC_REQ_READ_FLAG_OFF 0x05u
#define FI_DESC_REQ_WRITE_FLAG_OFF 0x06u

/*
 * Descriptor layout (little endian, exactly as observed):
 *   +0x00 u32 config mirror 0     +0x04 u32 config mirror 1
 *   +0x08 u8  field (<= 0x0E)     +0x09 u8  mode (1/2)
 *   +0x0A 0x15-byte block (magic 0x5DFF09E4 at +0x0A)
 *   +0x0E u8  status (inside the block at block+4)
 *   +0x1F u32 backup 0            +0x23 u32 backup 1
 *   +0x27 12-byte device UID
 */
typedef struct {
    const fi_hal_t *hal;
    uint8_t raw[FI_DESC_TOTAL_LEN];
    uint8_t cfg[FI_CFG_LEN];
    /* Runtime 0x1606/0x1605 request state, never written to flash. */
    uint8_t request[7];
    bool loaded;
    bool available; /* false after a failed startup read */
} fi_descriptor_t;

void fi_descriptor_init(fi_descriptor_t *desc, const fi_hal_t *hal);

/* Reads page 0x08003800 (0x1F bytes) and config block 0x08003C00 (0x28
 * bytes), sanitises fields, repairs an invalid magic/status pair and fills
 * backups/device UID.  Returns the first HAL error, if any. */
rm_err_t fi_descriptor_load(fi_descriptor_t *desc);

/* Erase + program 0x1F words from the descriptor RAM image. */
rm_err_t fi_descriptor_save(fi_descriptor_t *desc);

bool fi_descriptor_magic_valid(const fi_descriptor_t *desc);
uint8_t fi_descriptor_mode(const fi_descriptor_t *desc);
rm_err_t fi_descriptor_set_mode(fi_descriptor_t *desc, uint8_t mode);

/* 0x31 payload: 0x15-byte block starting at descriptor +0x0A.  Requires a
 * valid magic; on failure the descriptor is untouched. */
rm_err_t fi_descriptor_set_block(fi_descriptor_t *desc,
                                 const uint8_t block[FI_DESC_BLOCK_LEN]);
const uint8_t *fi_descriptor_block(const fi_descriptor_t *desc);

/* 0x32/0x33 reply block, after repairing an invalid descriptor. */
rm_err_t fi_descriptor_get_block(fi_descriptor_t *desc,
                                 uint8_t out[FI_DESC_BLOCK_LEN]);

/* 0x80 payload: backup u32, backup u32, 12-byte UID, u32 zero. */
rm_err_t fi_descriptor_get_info(const fi_descriptor_t *desc,
                                uint8_t out[FI_DESC_INFO_LEN]);

/* 0x1606 request fields at +0x00..+0x04 (block, half, sender address). */
rm_err_t fi_descriptor_set_request(fi_descriptor_t *desc, uint8_t block,
                                   uint8_t half, uint8_t sender_type,
                                   uint8_t sender_id);

/* Request flags at +0x05 (0x1606 read marker) / +0x06 (0x1605 write flag). */
void fi_descriptor_set_pending(fi_descriptor_t *desc, bool write_pending,
                               bool read_pending);

void fi_descriptor_set_device_uid(fi_descriptor_t *desc,
                                  const uint8_t uid[FI_DESC_UID_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* FI_DESCRIPTOR_H */
