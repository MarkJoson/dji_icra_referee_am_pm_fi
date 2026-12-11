#ifndef AM_SELFTEST_H
#define AM_SELFTEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"
#include "am/am_params.h"
#include "am/am_telemetry.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM boot/self-test hooks (reports/AM_report.md 6.4, 8.2).
 *
 * Boot integrity: the bootloader publishes a 0x2C-byte block at 0x08004800.
 * The app copies it, computes CRC16 over the 12-byte UID with seed 0x1862
 * (the original computes the CRC but does not compare it), and checks the
 * magic 0x97090100 at block offset 0x28.  On mismatch the original rewrites
 * option byte 0xBB; the repair is exposed as an optional HAL callback and is
 * attempted once before reporting RM_ERR_CRC.
 *
 * ADC self-sample: 4 x 512 uint16 samples, average of each channel (sum >> 9)
 * written to means[].  The original requires a plausible non-zero signal
 * (average > 10 counts) before starting the attack task; the same check is
 * applied here.
 *
 * Fault hooks: HardFault drives the PA11/PA12 fault indication; CAN1_SCE
 * marks armor channel 1 as state 1 (0x0800BABC(1,1)).  Error report 0x1101 is
 * queued through the telemetry layer.
 */

#define AM_SELFTEST_BOOT_META_SIZE 0x2Cu
#define AM_SELFTEST_BOOT_MAGIC_OFFSET 0x28u
#define AM_SELFTEST_UID_CRC_SEED 0x1862u
#define AM_SELFTEST_MIN_MEAN 10u

typedef struct am_selftest {
    const am_hal_t *hal;
    am_telemetry_t *telemetry;
    uint16_t uid_crc;
    bool boot_checked;
    bool boot_ok;
} am_selftest_t;

rm_err_t am_selftest_init(am_selftest_t *st, const am_hal_t *hal,
                          am_telemetry_t *telemetry);

rm_err_t am_selftest_boot_check(am_selftest_t *st,
                                const uint8_t uid[AM_PARAMS_UID_SIZE],
                                bool *repaired);

rm_err_t am_selftest_adc_selfsample(const uint16_t *samples,
                                    size_t samples_per_ch,
                                    uint16_t means[4]);

rm_err_t am_selftest_report_error(am_selftest_t *st, uint8_t code,
                                  const uint8_t *detail, size_t len);

void am_selftest_hardfault(am_selftest_t *st);
void am_selftest_can_sce(am_selftest_t *st);

#ifdef __cplusplus
}
#endif

#endif /* AM_SELFTEST_H */
