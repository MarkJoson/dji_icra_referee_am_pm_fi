#include "mock_am_hal.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint32_t m_now(void *ctx)
{
    return ((mock_am_hal_t *)ctx)->now_ms;
}

static rm_err_t m_adc_start(void *ctx, uint16_t *buf, size_t samples_per_ch,
                            am_hal_adc_half_cb_t half_cb,
                            am_hal_adc_full_cb_t full_cb, void *cb_user)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;

    if ((buf == NULL) || (samples_per_ch == 0u)) {
        return RM_ERR_PARAM;
    }
    m->adc_buf = buf;
    m->adc_samples_per_ch = samples_per_ch;
    m->half_cb = half_cb;
    m->full_cb = full_cb;
    m->adc_user = cb_user;
    return RM_OK;
}

static rm_err_t m_adc_stop(void *ctx)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;

    m->adc_buf = NULL;
    m->half_cb = NULL;
    m->full_cb = NULL;
    return RM_OK;
}

static rm_err_t m_pwm(void *ctx, uint8_t timer, uint8_t channel,
                      uint16_t permille)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;

    if ((timer < 3u) || (timer > 4u) || (channel < 1u) || (channel > 4u) ||
        (permille > 1000u)) {
        return RM_ERR_PARAM;
    }
    m->pwm[timer - 3u][channel - 1u] = permille;
    return RM_OK;
}

static rm_err_t m_can_send(void *ctx, uint32_t id, const uint8_t *data,
                           size_t len)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;
    mock_am_can_msg_t *msg;

    if ((data == NULL) || (len > MOCK_AM_CAN_DATA)) {
        return RM_ERR_PARAM;
    }
    if (m->can_count >= MOCK_AM_CAN_QUEUE) {
        m->can_dropped++;
        return RM_ERR_BUSY;
    }
    msg = &m->can[(m->can_head + m->can_count) % MOCK_AM_CAN_QUEUE];
    msg->id = id;
    msg->len = (uint8_t)len;
    memcpy(msg->data, data, len);
    m->can_count++;
    return RM_OK;
}

static rm_err_t m_flash_read(void *ctx, am_flash_page_t page, uint32_t offset,
                             void *buf, size_t len)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;
    const uint8_t *src;
    size_t size;

    if (buf == NULL) {
        return RM_ERR_PARAM;
    }
    switch (page) {
    case AM_FLASH_PAGE_FACTORY:
        src = m->flash_factory;
        size = sizeof(m->flash_factory);
        break;
    case AM_FLASH_PAGE_USER:
        src = m->flash_user;
        size = sizeof(m->flash_user);
        break;
    case AM_FLASH_PAGE_USER_BACKUP:
        src = m->flash_user_backup;
        size = sizeof(m->flash_user_backup);
        break;
    case AM_FLASH_PAGE_BOOT_META:
        src = m->flash_boot;
        size = sizeof(m->flash_boot);
        break;
    default:
        return RM_ERR_PARAM;
    }
    if ((offset > size) || (len > (size - offset))) {
        return RM_ERR_LEN;
    }
    memcpy(buf, &src[offset], len);
    return RM_OK;
}

static rm_err_t m_flash_write(void *ctx, am_flash_page_t page,
                              const void *data, size_t len)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;
    uint8_t *dst;
    size_t size;

    if (m->flash_write_fail) {
        return RM_ERR_IO;
    }
    if (data == NULL) {
        return RM_ERR_PARAM;
    }
    switch (page) {
    case AM_FLASH_PAGE_FACTORY:
        dst = m->flash_factory;
        size = sizeof(m->flash_factory);
        break;
    case AM_FLASH_PAGE_USER:
        dst = m->flash_user;
        size = sizeof(m->flash_user);
        break;
    case AM_FLASH_PAGE_USER_BACKUP:
        dst = m->flash_user_backup;
        size = sizeof(m->flash_user_backup);
        break;
    case AM_FLASH_PAGE_BOOT_META:
        dst = m->flash_boot;
        size = sizeof(m->flash_boot);
        break;
    default:
        return RM_ERR_PARAM;
    }
    if (len > size) {
        return RM_ERR_LEN;
    }
    memcpy(dst, data, len);
    return RM_OK;
}

static rm_err_t m_flash_erase(void *ctx, am_flash_page_t page)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;
    uint8_t *dst;
    size_t size;

    switch (page) {
    case AM_FLASH_PAGE_FACTORY:
        dst = m->flash_factory;
        size = sizeof(m->flash_factory);
        break;
    case AM_FLASH_PAGE_USER:
        dst = m->flash_user;
        size = sizeof(m->flash_user);
        break;
    case AM_FLASH_PAGE_USER_BACKUP:
        dst = m->flash_user_backup;
        size = sizeof(m->flash_user_backup);
        break;
    case AM_FLASH_PAGE_BOOT_META:
        dst = m->flash_boot;
        size = sizeof(m->flash_boot);
        break;
    default:
        return RM_ERR_PARAM;
    }
    memset(dst, 0xFF, size);
    return RM_OK;
}

static rm_err_t m_flash_write_at(void *ctx, am_flash_page_t page,
                                 uint32_t offset, const void *data, size_t len)
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;
    uint8_t *dst;
    size_t size;

    if (m->flash_write_fail) {
        return RM_ERR_IO;
    }
    switch (page) {
    case AM_FLASH_PAGE_FACTORY:
        dst = m->flash_factory;
        size = sizeof(m->flash_factory);
        break;
    case AM_FLASH_PAGE_USER:
        dst = m->flash_user;
        size = sizeof(m->flash_user);
        break;
    case AM_FLASH_PAGE_USER_BACKUP:
        dst = m->flash_user_backup;
        size = sizeof(m->flash_user_backup);
        break;
    case AM_FLASH_PAGE_BOOT_META:
        dst = m->flash_boot;
        size = sizeof(m->flash_boot);
        break;
    default:
        return RM_ERR_PARAM;
    }
    if ((offset > size) || (len > (size - offset))) {
        return RM_ERR_LEN;
    }
    memcpy(&dst[offset], data, len);
    return RM_OK;
}

static rm_err_t m_uid(void *ctx, uint8_t uid[12])
{
    mock_am_hal_t *m = (mock_am_hal_t *)ctx;

    memcpy(uid, m->uid, sizeof(m->uid));
    return RM_OK;
}

static void m_reset(void *ctx)
{
    ((mock_am_hal_t *)ctx)->reset_called = true;
}

static void m_fault(void *ctx, bool active)
{
    ((mock_am_hal_t *)ctx)->fault = active;
}

static rm_err_t m_repair(void *ctx)
{
    ((mock_am_hal_t *)ctx)->option_repaired = true;
    return RM_OK;
}

void mock_am_hal_init(mock_am_hal_t *m)
{
    static const uint8_t k_uid[12] = {0x01u, 0x02u, 0x03u, 0x04u,
                                      0x05u, 0x06u, 0x07u, 0x08u,
                                      0x09u, 0x0Au, 0x0Bu, 0x0Cu};

    memset(m, 0, sizeof(*m));
    memcpy(m->uid, k_uid, sizeof(k_uid));
    m->hal.ctx = m;
    m->hal.now_ms = m_now;
    m->hal.adc_dma_start = m_adc_start;
    m->hal.adc_dma_stop = m_adc_stop;
    m->hal.tim_pwm_set_duty = m_pwm;
    m->hal.can_send = m_can_send;
    m->hal.flash_read_page = m_flash_read;
    m->hal.flash_write_page = m_flash_write;
    m->hal.flash_erase_page = m_flash_erase;
    m->hal.flash_write_page_at = m_flash_write_at;
    m->hal.uid_read = m_uid;
    m->hal.system_reset = m_reset;
    m->hal.fault_indicate = m_fault;
    m->hal.option_byte_repair = m_repair;
}

const am_hal_t *mock_am_hal_ops(mock_am_hal_t *m)
{
    return &m->hal;
}

void mock_am_hal_advance(mock_am_hal_t *m, uint32_t ms)
{
    m->now_ms += ms;
}

void mock_am_hal_fire_half(mock_am_hal_t *m)
{
    if (m->half_cb != NULL) {
        m->half_cb(m->adc_user);
    }
}

void mock_am_hal_fire_full(mock_am_hal_t *m)
{
    if (m->full_cb != NULL) {
        m->full_cb(m->adc_user);
    }
}

size_t mock_am_hal_can_count(const mock_am_hal_t *m)
{
    return m->can_count;
}

const mock_am_can_msg_t *mock_am_hal_can_at(const mock_am_hal_t *m, size_t i)
{
    if (i >= m->can_count) {
        return NULL;
    }
    return &m->can[(m->can_head + i) % MOCK_AM_CAN_QUEUE];
}

void mock_am_hal_can_clear(mock_am_hal_t *m)
{
    m->can_head = 0u;
    m->can_count = 0u;
    m->can_dropped = 0u;
}
