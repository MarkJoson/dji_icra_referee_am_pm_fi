#include "mock_fi_hal.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static rm_err_t m_spi(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;

    (void)tx;
    if (rx != NULL) {
        memset(rx, m->spi_rx, len);
    }
    return RM_OK;
}

static void m_cs_assert(void *ctx)
{
    ((mock_fi_hal_t *)ctx)->cs = true;
}

static void m_cs_release(void *ctx)
{
    ((mock_fi_hal_t *)ctx)->cs = false;
}

static void m_reset(void *ctx, bool asserted)
{
    ((mock_fi_hal_t *)ctx)->reset = asserted;
}

static void m_delay(void *ctx, uint32_t ms)
{
    ((mock_fi_hal_t *)ctx)->now_ms += ms;
}

static uint32_t m_now(void *ctx)
{
    return ((mock_fi_hal_t *)ctx)->now_ms;
}

static rm_err_t m_gpio(void *ctx, uint8_t port, uint16_t pins, bool high)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;

    if (port > 1u) {
        return RM_ERR_PARAM;
    }
    if (high) {
        m->gpio_state[port] |= pins;
    } else {
        m->gpio_state[port] &= (uint16_t)~pins;
    }
    return RM_OK;
}

static rm_err_t m_can(void *ctx, uint32_t id, const uint8_t *data, uint8_t len)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;
    mock_fi_can_t *msg;

    if ((data == NULL) || (len > 8u) || (m->can_count >= MOCK_FI_CAN_QUEUE)) {
        return RM_ERR_PARAM;
    }
    msg = &m->can[m->can_count++];
    msg->id = id;
    msg->len = len;
    memcpy(msg->data, data, len);
    return RM_OK;
}

static rm_err_t m_flash_read(void *ctx, uint32_t addr, void *dst, size_t len)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;
    uint32_t off;

    if (addr == 0x1FFFF7ACu) {
        if (len > sizeof(m->uid)) {
            return RM_ERR_LEN;
        }
        memcpy(dst, m->uid, len);
        return RM_OK;
    }
    if ((addr < 0x08003800u) || (addr >= 0x08003800u + MOCK_FI_FLASH_SIZE)) {
        return RM_ERR_PARAM;
    }
    off = addr - 0x08003800u;
    if ((off + len) > MOCK_FI_FLASH_SIZE) {
        return RM_ERR_LEN;
    }
    memcpy(dst, &m->flash[off], len);
    return RM_OK;
}

static rm_err_t m_flash_write(void *ctx, uint32_t addr, const void *src,
                              size_t len)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;
    uint32_t off;

    if ((addr < 0x08003800u) || (addr >= 0x08003800u + MOCK_FI_FLASH_SIZE)) {
        return RM_ERR_PARAM;
    }
    off = addr - 0x08003800u;
    if ((off + len) > MOCK_FI_FLASH_SIZE) {
        return RM_ERR_LEN;
    }
    memcpy(&m->flash[off], src, len);
    return RM_OK;
}

static rm_err_t m_flash_erase(void *ctx, uint32_t addr)
{
    mock_fi_hal_t *m = (mock_fi_hal_t *)ctx;
    uint32_t off;

    if ((addr < 0x08003800u) || (addr >= 0x08003800u + MOCK_FI_FLASH_SIZE)) {
        return RM_ERR_PARAM;
    }
    off = addr - 0x08003800u;
    if ((off + 0x400u) > MOCK_FI_FLASH_SIZE) {
        return RM_ERR_LEN;
    }
    memset(&m->flash[off], 0xFF, 0x400u);
    return RM_OK;
}

static uint32_t m_irq_save(void *ctx)
{
    (void)ctx;
    return 0u;
}

static void m_irq_restore(void *ctx, uint32_t state)
{
    (void)ctx;
    (void)state;
}

static void m_system_reset(void *ctx)
{
    ((mock_fi_hal_t *)ctx)->reset_count++;
}

void mock_fi_hal_init(mock_fi_hal_t *m)
{
    memset(m, 0, sizeof(*m));
    m->spi_rx = 0u;
    m->hal.ctx = m;
    m->hal.spi_transfer = m_spi;
    m->hal.spi_cs_assert = m_cs_assert;
    m->hal.spi_cs_release = m_cs_release;
    m->hal.rfid_reset = m_reset;
    m->hal.delay_ms = m_delay;
    m->hal.now_ms = m_now;
    m->hal.gpio_write = m_gpio;
    m->hal.can_send = m_can;
    m->hal.flash_read = m_flash_read;
    m->hal.flash_write = m_flash_write;
    m->hal.flash_erase_page = m_flash_erase;
    m->hal.irq_save = m_irq_save;
    m->hal.irq_restore = m_irq_restore;
    m->hal.system_reset = m_system_reset;
}

const fi_hal_t *mock_fi_hal_ops(mock_fi_hal_t *m)
{
    return &m->hal;
}

void mock_fi_hal_advance(mock_fi_hal_t *m, uint32_t ms)
{
    m->now_ms += ms;
}
