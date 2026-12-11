#ifndef FI_HAL_H
#define FI_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* FI board pins used by the reconstructed firmware. */
#define FI_HAL_GPIOA 0u
#define FI_HAL_GPIOB 1u

#define FI_HAL_PIN(n) ((uint16_t)(1u << (n)))
#define FI_HAL_PA0 FI_HAL_PIN(0)
#define FI_HAL_PA1 FI_HAL_PIN(1)
#define FI_HAL_PA2 FI_HAL_PIN(2) /* RFID reset */
#define FI_HAL_PA4 FI_HAL_PIN(4) /* RFID chip select */
#define FI_HAL_PB3 FI_HAL_PIN(3)
#define FI_HAL_PB4 FI_HAL_PIN(4)
#define FI_HAL_PB5 FI_HAL_PIN(5)

/*
 * Board/HAL boundary for the FI module.
 *
 * Every callback receives hal->ctx.  Optional callbacks may be NULL; the
 * inline helpers below turn a missing callback into a safe error/no-op.
 * spi_transfer() performs one full-duplex transfer and may be called with
 * rx == NULL (the receive bytes are then discarded).  CS/reset are separate
 * callbacks because the reference toggles PA4 around every register access.
 */
typedef struct fi_hal {
    void *ctx;

    rm_err_t (*spi_transfer)(void *ctx, const uint8_t *tx, uint8_t *rx,
                             size_t len);
    void (*spi_cs_assert)(void *ctx);
    void (*spi_cs_release)(void *ctx);
    void (*rfid_reset)(void *ctx, bool asserted);
    void (*delay_ms)(void *ctx, uint32_t ms);
    uint32_t (*now_ms)(void *ctx);

    /* port is FI_HAL_GPIOA/FI_HAL_GPIOB; high is the electrical level. */
    rm_err_t (*gpio_write)(void *ctx, uint8_t port, uint16_t pins, bool high);

    rm_err_t (*can_send)(void *ctx, uint32_t can_id, const uint8_t *data,
                         uint8_t len);

    rm_err_t (*flash_read)(void *ctx, uint32_t addr, void *dst, size_t len);
    rm_err_t (*flash_write)(void *ctx, uint32_t addr, const void *src,
                            size_t len);
    rm_err_t (*flash_erase_page)(void *ctx, uint32_t addr);

    /* Critical-section hook; NULL means "nothing to protect" (host mock). */
    uint32_t (*irq_save)(void *ctx);
    void (*irq_restore)(void *ctx, uint32_t state);
    void (*system_reset)(void *ctx);
} fi_hal_t;

static inline rm_err_t fi_hal_spi_transfer(const fi_hal_t *hal,
                                           const uint8_t *tx, uint8_t *rx,
                                           size_t len)
{
    if ((hal == NULL) || (hal->spi_transfer == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->spi_transfer(hal->ctx, tx, rx, len);
}

static inline void fi_hal_cs_assert(const fi_hal_t *hal)
{
    if ((hal != NULL) && (hal->spi_cs_assert != NULL)) {
        hal->spi_cs_assert(hal->ctx);
    }
}

static inline void fi_hal_cs_release(const fi_hal_t *hal)
{
    if ((hal != NULL) && (hal->spi_cs_release != NULL)) {
        hal->spi_cs_release(hal->ctx);
    }
}

static inline void fi_hal_rfid_reset(const fi_hal_t *hal, bool asserted)
{
    if ((hal != NULL) && (hal->rfid_reset != NULL)) {
        hal->rfid_reset(hal->ctx, asserted);
    }
}

static inline void fi_hal_delay_ms(const fi_hal_t *hal, uint32_t ms)
{
    if ((hal != NULL) && (hal->delay_ms != NULL) && (ms != 0u)) {
        hal->delay_ms(hal->ctx, ms);
    }
}

static inline uint32_t fi_hal_now_ms(const fi_hal_t *hal)
{
    if ((hal == NULL) || (hal->now_ms == NULL)) {
        return 0u;
    }
    return hal->now_ms(hal->ctx);
}

static inline rm_err_t fi_hal_gpio_write(const fi_hal_t *hal, uint8_t port,
                                         uint16_t pins, bool high)
{
    if ((hal == NULL) || (hal->gpio_write == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->gpio_write(hal->ctx, port, pins, high);
}

static inline rm_err_t fi_hal_can_send(const fi_hal_t *hal, uint32_t can_id,
                                       const uint8_t *data, uint8_t len)
{
    if ((hal == NULL) || (hal->can_send == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->can_send(hal->ctx, can_id, data, len);
}

static inline rm_err_t fi_hal_flash_read(const fi_hal_t *hal, uint32_t addr,
                                         void *dst, size_t len)
{
    if ((hal == NULL) || (hal->flash_read == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->flash_read(hal->ctx, addr, dst, len);
}

static inline rm_err_t fi_hal_flash_write(const fi_hal_t *hal, uint32_t addr,
                                          const void *src, size_t len)
{
    if ((hal == NULL) || (hal->flash_write == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->flash_write(hal->ctx, addr, src, len);
}

static inline rm_err_t fi_hal_flash_erase_page(const fi_hal_t *hal,
                                               uint32_t addr)
{
    if ((hal == NULL) || (hal->flash_erase_page == NULL)) {
        return RM_ERR_PARAM;
    }
    return hal->flash_erase_page(hal->ctx, addr);
}

static inline uint32_t fi_hal_irq_save(const fi_hal_t *hal)
{
    if ((hal == NULL) || (hal->irq_save == NULL)) {
        return 0u;
    }
    return hal->irq_save(hal->ctx);
}

static inline void fi_hal_irq_restore(const fi_hal_t *hal, uint32_t state)
{
    if ((hal != NULL) && (hal->irq_restore != NULL)) {
        hal->irq_restore(hal->ctx, state);
    }
}

static inline void fi_hal_system_reset(const fi_hal_t *hal)
{
    if ((hal != NULL) && (hal->system_reset != NULL)) {
        hal->system_reset(hal->ctx);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* FI_HAL_H */
