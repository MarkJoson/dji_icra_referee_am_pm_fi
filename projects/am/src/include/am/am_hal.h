#ifndef AM_HAL_H
#define AM_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM board abstraction (L0/L1 boundary).
 *
 * The AM application never touches registers or absolute addresses.  The
 * integration layer provides an am_hal_t instance (STM32F3 SPL adapter on
 * target, mock on host).  All callbacks are optional; a module that needs a
 * missing callback returns RM_ERR_UNSUPPORTED.
 *
 * ADC DMA contract:
 *   - the caller supplies a buffer of 4 channels x samples_per_ch uint16_t,
 *     channel-major: buf[ch * samples_per_ch + i].
 *   - the HAL invokes half_cb when the first half of the transfer completes
 *     and full_cb when the second half completes.
 *   - the ISR context only reads the buffer and posts the event.
 *
 * Flash pages are logical, not addresses; the adapter maps them to the
 * external memory contract (factory 0x0801E000, user 0x0801F800, boot meta
 * 0x08004800 on STM32F303).
 */

typedef enum {
    AM_FLASH_PAGE_FACTORY = 0, /* factory default record (0x4C bytes)      */
    AM_FLASH_PAGE_USER = 1,    /* persistent user record (0xE0 bytes)      */
    AM_FLASH_PAGE_BOOT_META = 2, /* bootloader hand-off block (0x2C bytes) */
    /* Committed copy of the user page, mapped to a separate physical page so
     * a failed user-page erase still leaves a bootable record. */
    AM_FLASH_PAGE_USER_BACKUP = 3,
    AM_FLASH_PAGE_COUNT = 4
} am_flash_page_t;

typedef void (*am_hal_adc_half_cb_t)(void *user);
typedef void (*am_hal_adc_full_cb_t)(void *user);

typedef struct am_hal {
    void *ctx;

    /* ---- board / time ------------------------------------------------- */
    uint32_t (*now_ms)(void *ctx);

    /* ---- ADC + DMA ---------------------------------------------------- */
    rm_err_t (*adc_dma_start)(void *ctx, uint16_t *buf, size_t samples_per_ch,
                              am_hal_adc_half_cb_t half_cb,
                              am_hal_adc_full_cb_t full_cb, void *cb_user);
    rm_err_t (*adc_dma_stop)(void *ctx);

    /* ---- TIM PWM (timer 3/4, channel 1..4), duty in permille ---------- */
    rm_err_t (*tim_pwm_set_duty)(void *ctx, uint8_t timer, uint8_t channel,
                                 uint16_t permille);

    /* ---- CAN ---------------------------------------------------------- */
    rm_err_t (*can_send)(void *ctx, uint32_t id, const uint8_t *data,
                         size_t len);

    /* ---- FLASH -------------------------------------------------------- */
    rm_err_t (*flash_read_page)(void *ctx, am_flash_page_t page,
                                uint32_t offset, void *buf, size_t len);
    rm_err_t (*flash_write_page)(void *ctx, am_flash_page_t page,
                                 const void *data, size_t len);
    /* Optional staged-programming pair.  When both are present the params
     * writer can erase once, write the tail, and commit the header CRC last
     * so an interrupted save is never published as a valid record. */
    rm_err_t (*flash_erase_page)(void *ctx, am_flash_page_t page);
    rm_err_t (*flash_write_page_at)(void *ctx, am_flash_page_t page,
                                    uint32_t offset, const void *data,
                                    size_t len);

    /* ---- platform services (optional) --------------------------------- */
    rm_err_t (*uid_read)(void *ctx, uint8_t uid[12]);
    void (*system_reset)(void *ctx);
    void (*fault_indicate)(void *ctx, bool active);
    rm_err_t (*option_byte_repair)(void *ctx);
} am_hal_t;

static inline uint32_t am_hal_now_ms(const am_hal_t *hal)
{
    if ((hal == NULL) || (hal->now_ms == NULL)) {
        return 0u;
    }
    return hal->now_ms(hal->ctx);
}

#ifdef __cplusplus
}
#endif

#endif /* AM_HAL_H */
