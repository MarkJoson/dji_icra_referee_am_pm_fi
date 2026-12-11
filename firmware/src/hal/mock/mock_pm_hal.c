#include "mock_pm_hal.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static rm_err_t m_adc_start(pm_adc_frame_cb_t cb, void *cb_user, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;

    if (cb == NULL) {
        return RM_ERR_PARAM;
    }
    m->adc_cb = cb;
    m->adc_user = cb_user;
    return RM_OK;
}

static void m_adc_stop(void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    m->adc_cb = NULL;
}

static rm_err_t m_gpio_write(uint8_t port, uint8_t pin, bool level,
                             void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;

    if ((port < 1u) || (port > 3u) || (pin > 15u)) {
        return RM_ERR_PARAM;
    }
    if (m->fail_gpio ||
        ((pin < 16u) && ((m->fail_gpio_mask & (1u << pin)) != 0u))) {
        return RM_ERR_IO;
    }
    m->gpio[port - 1u][pin] = level;
    if (m->gpio_write_hook != NULL) {
        m->gpio_write_hook(m->gpio_write_user);
    }
    return RM_OK;
}

static rm_err_t m_gpio_read(uint8_t port, uint8_t pin, bool *level,
                            void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;

    if ((port < 1u) || (port > 3u) || (pin > 15u) || (level == NULL)) {
        return RM_ERR_PARAM;
    }
    if (m->fail_gpio_read) {
        return RM_ERR_IO;
    }
    if ((pin < 16u) && ((m->readback_high_mask & (1u << pin)) != 0u)) {
        *level = true;
    } else {
        *level = m->gpio[port - 1u][pin];
    }
    return RM_OK;
}

static rm_err_t m_gpio_toggle(uint8_t port, uint8_t pin, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;

    if ((port < 1u) || (port > 3u) || (pin > 15u)) {
        return RM_ERR_PARAM;
    }
    m->gpio[port - 1u][pin] = !m->gpio[port - 1u][pin];
    return RM_OK;
}

static bool m_exti_pending(uint16_t mask, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    return (m->exti & mask) != 0u;
}

static rm_err_t m_exti_clear(uint16_t mask, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    m->exti &= (uint16_t)~mask;
    return RM_OK;
}

static rm_err_t m_exti_trigger(uint16_t mask, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    m->exti |= mask;
    return RM_OK;
}

static rm_err_t m_can_send(uint8_t bus, uint32_t id, const uint8_t *data,
                           uint8_t len, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    mock_pm_can_t *msg;

    if ((data == NULL) || (len > 8u) || (m->can_count >= MOCK_PM_CAN_DEPTH)) {
        return RM_ERR_PARAM;
    }
    msg = &m->can[m->can_count++];
    msg->bus = bus;
    msg->id = id;
    msg->len = len;
    memcpy(msg->data, data, len);
    return RM_OK;
}

static rm_err_t m_can_ext_send(const uint8_t *data, size_t len, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;

    if ((data == NULL) || (len > 8u) || (m->can_count >= MOCK_PM_CAN_DEPTH)) {
        return RM_ERR_PARAM;
    }
    m->can_count++;
    return RM_OK;
}

static rm_err_t m_frame_send(rm_addr_t receiver, uint16_t cmd,
                             const uint8_t *payload, size_t len, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    mock_pm_frame_t *f;

    if ((payload == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    if ((len > sizeof(m->frames[0].data)) ||
        (m->frame_count >= MOCK_PM_FRAME_DEPTH)) {
        return RM_ERR_PARAM;
    }
    f = &m->frames[m->frame_count++];
    f->receiver = receiver;
    f->cmd = cmd;
    f->len = len;
    if (len != 0u) {
        memcpy(f->data, payload, len);
    }
    return RM_OK;
}

static rm_err_t m_uart_send(uint8_t port, const uint8_t *data, size_t len,
                            void *hal_user)
{
    (void)port;
    (void)data;
    (void)len;
    (void)hal_user;
    return RM_OK;
}

static mock_pm_env_t *find_env(mock_pm_hal_t *m, const char *key)
{
    size_t i;

    for (i = 0u; i < MOCK_PM_ENV_DEPTH; ++i) {
        if (m->env[i].used && (strcmp(m->env[i].key, key) == 0)) {
            return &m->env[i];
        }
    }
    return NULL;
}

static rm_err_t m_env_get(const char *key, void *buf, size_t cap,
                          size_t *out_len, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    mock_pm_env_t *e;

    if (m->env_get_hook != NULL) {
        m->env_get_hook(m->env_get_user);
    }
    e = find_env(m, key);
    if ((e == NULL) || (out_len == NULL) || (buf == NULL) || (e->len > cap)) {
        return RM_ERR_NOT_FOUND;
    }
    memcpy(buf, e->data, e->len);
    *out_len = e->len;
    return RM_OK;
}

static rm_err_t m_env_set(const char *key, const void *buf, size_t len,
                          void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    mock_pm_env_t *e = find_env(m, key);
    size_t i;

    if (m->fail_env_set) {
        return RM_ERR_IO;
    }
    if ((buf == NULL) || (len > MOCK_PM_ENV_DATA) || (strlen(key) >= 32u)) {
        return RM_ERR_PARAM;
    }
    if (e == NULL) {
        for (i = 0u; i < MOCK_PM_ENV_DEPTH; ++i) {
            if (!m->env[i].used) {
                e = &m->env[i];
                e->used = true;
                strcpy(e->key, key);
                break;
            }
        }
    }
    if (e == NULL) {
        return RM_ERR_NOMEM;
    }
    memcpy(e->data, buf, len);
    e->len = len;
    return RM_OK;
}

static rm_err_t m_env_erase(const char *key, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    mock_pm_env_t *e = find_env(m, key);

    if (e == NULL) {
        return RM_ERR_NOT_FOUND;
    }
    memset(e, 0, sizeof(*e));
    return RM_OK;
}

static rm_err_t m_uid(uint8_t out[12], void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    memcpy(out, m->uid, 12u);
    return RM_OK;
}

static rm_err_t m_rng(uint8_t *buf, size_t len, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    size_t i;

    for (i = 0u; i < len; ++i) {
        m->rng_state = m->rng_state * 1664525u + 1013904223u;
        buf[i] = (uint8_t)(m->rng_state >> 24);
    }
    return RM_OK;
}

static uint32_t m_now(void *hal_user)
{
    return ((mock_pm_hal_t *)hal_user)->now_ms;
}

static void m_delay(uint32_t ms, void *hal_user)
{
    ((mock_pm_hal_t *)hal_user)->now_ms += ms;
}

static rm_err_t m_log(const char *msg, void *hal_user)
{
    (void)msg;
    ((mock_pm_hal_t *)hal_user)->log_count++;
    return RM_OK;
}

static rm_err_t m_reset(void *hal_user)
{
    ((mock_pm_hal_t *)hal_user)->reset_count++;
    return RM_OK;
}

static uint32_t m_irq_save(void *hal_user)
{
    (void)hal_user;
    return 0u;
}

static void m_irq_restore(void *hal_user, uint32_t state)
{
    (void)hal_user;
    (void)state;
}

static rm_err_t m_test_exchange(const uint8_t *tx, size_t tx_len, uint8_t *rx,
                                size_t rx_cap, size_t *rx_len,
                                uint32_t timeout_ms, void *hal_user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)hal_user;
    size_t n = (tx_len < sizeof(m->test_rx)) ? tx_len : sizeof(m->test_rx);

    (void)timeout_ms;
    memcpy(m->test_rx, tx, n);
    m->test_rx_len = n;
    if ((rx == NULL) || (rx_cap < n) || (rx_len == NULL)) {
        return RM_ERR_LEN;
    }
    memcpy(rx, m->test_rx, n);
    *rx_len = n;
    return RM_OK;
}

void mock_pm_hal_init(mock_pm_hal_t *m)
{
    static const uint8_t k_uid[12] = {0xAAu, 0xBBu, 0xCCu, 0xDDu,
                                      0xEEu, 0xFFu, 0x11u, 0x22u,
                                      0x33u, 0x44u, 0x55u, 0x66u};

    memset(m, 0, sizeof(*m));
    memcpy(m->uid, k_uid, sizeof(k_uid));
    /* Short inputs are active-low with pull-ups: idle level is high. */
    m->gpio[PM_GPIO_PORT_B - 1u][12u] = true;
    m->gpio[PM_GPIO_PORT_B - 1u][13u] = true;
    m->gpio[PM_GPIO_PORT_B - 1u][14u] = true;
    m->rng_state = 0x12345678u;
    m->hal.ops = NULL; /* filled below */
    /* pm_hal_t is a pair {ops,user}; the ops table is static per instance. */
}

/* The pm_hal_t API is a static ops table + user pointer.  Build one per mock
 * instance via the accessor below. */
static const pm_hal_ops_t k_ops = {
    .adc_scan_start = m_adc_start,
    .adc_scan_stop = m_adc_stop,
    .gpio_write = m_gpio_write,
    .gpio_read = m_gpio_read,
    .gpio_toggle = m_gpio_toggle,
    .exti_pending = m_exti_pending,
    .exti_clear = m_exti_clear,
    .exti_trigger = m_exti_trigger,
    .can_send = m_can_send,
    .can_ext_send = m_can_ext_send,
    .frame_send = m_frame_send,
    .uart_send = m_uart_send,
    .env_get = m_env_get,
    .env_set = m_env_set,
    .env_erase = m_env_erase,
    .uid_read = m_uid,
    .rng = m_rng,
    .now_ms = m_now,
    .delay_ms = m_delay,
    .log = m_log,
    .system_reset = m_reset,
    .test_exchange = m_test_exchange,
    .irq_save = m_irq_save,
    .irq_restore = m_irq_restore,
};

const pm_hal_t *mock_pm_hal_ops(mock_pm_hal_t *m)
{
    m->hal.ops = &k_ops;
    m->hal.user = m;
    return &m->hal;
}

void mock_pm_hal_advance(mock_pm_hal_t *m, uint32_t ms)
{
    m->now_ms += ms;
}

void mock_pm_hal_fire_adc(mock_pm_hal_t *m, const uint16_t *samples,
                          size_t count)
{
    if (m->adc_cb != NULL) {
        m->adc_cb(m->adc_user, samples, count);
    }
}
