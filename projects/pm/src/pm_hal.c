#include "pm/pm_hal.h"

static bool pm_hal_ready(const pm_hal_t *hal)
{
    return (hal != NULL) && (hal->ops != NULL);
}

rm_err_t pm_hal_gpio_write(const pm_hal_t *hal, uint8_t port, uint8_t pin, bool level)
{
    if (!pm_hal_ready(hal) || (hal->ops->gpio_write == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->gpio_write(port, pin, level, hal->user);
}

rm_err_t pm_hal_gpio_read(const pm_hal_t *hal, uint8_t port, uint8_t pin, bool *level)
{
    if (!pm_hal_ready(hal) || (hal->ops->gpio_read == NULL) || (level == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->gpio_read(port, pin, level, hal->user);
}

rm_err_t pm_hal_gpio_toggle(const pm_hal_t *hal, uint8_t port, uint8_t pin)
{
    if (!pm_hal_ready(hal) || (hal->ops->gpio_toggle == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->gpio_toggle(port, pin, hal->user);
}

bool pm_hal_exti_pending(const pm_hal_t *hal, uint16_t mask)
{
    if (!pm_hal_ready(hal) || (hal->ops->exti_pending == NULL)) {
        return false;
    }
    return hal->ops->exti_pending(mask, hal->user);
}

rm_err_t pm_hal_exti_clear(const pm_hal_t *hal, uint16_t mask)
{
    if (!pm_hal_ready(hal) || (hal->ops->exti_clear == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->exti_clear(mask, hal->user);
}

rm_err_t pm_hal_exti_trigger(const pm_hal_t *hal, uint16_t mask)
{
    if (!pm_hal_ready(hal) || (hal->ops->exti_trigger == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->exti_trigger(mask, hal->user);
}

rm_err_t pm_hal_exti_enable(const pm_hal_t *hal, uint16_t mask)
{
    if (!pm_hal_ready(hal)) {
        return RM_ERR_UNSUPPORTED;
    }
    if (hal->ops->exti_enable == NULL) {
        return RM_OK; /* platform never masked the line */
    }
    return hal->ops->exti_enable(mask, hal->user);
}

rm_err_t pm_hal_can_send(const pm_hal_t *hal, uint8_t bus, uint32_t id,
                         const uint8_t *data, uint8_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->can_send == NULL) || (data == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->can_send(bus, id, data, len, hal->user);
}

rm_err_t pm_hal_can_ext_send(const pm_hal_t *hal, const uint8_t *data, size_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->can_ext_send == NULL) || (data == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->can_ext_send(data, len, hal->user);
}

rm_err_t pm_hal_frame_send(const pm_hal_t *hal, rm_addr_t receiver, uint16_t cmd,
                           const uint8_t *payload, size_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->frame_send == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    if ((payload == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    return hal->ops->frame_send(receiver, cmd, payload, len, hal->user);
}

rm_err_t pm_hal_uart_send(const pm_hal_t *hal, uint8_t port, const uint8_t *data,
                          size_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->uart_send == NULL) || (data == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->uart_send(port, data, len, hal->user);
}

rm_err_t pm_hal_env_get(const pm_hal_t *hal, const char *key, void *buf,
                        size_t cap, size_t *out_len)
{
    if (!pm_hal_ready(hal) || (hal->ops->env_get == NULL) ||
        (key == NULL) || (buf == NULL) || (out_len == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->env_get(key, buf, cap, out_len, hal->user);
}

rm_err_t pm_hal_env_set(const pm_hal_t *hal, const char *key, const void *buf,
                        size_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->env_set == NULL) ||
        (key == NULL) || (buf == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->env_set(key, buf, len, hal->user);
}

rm_err_t pm_hal_env_erase(const pm_hal_t *hal, const char *key)
{
    if (!pm_hal_ready(hal) || (hal->ops->env_erase == NULL) || (key == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->env_erase(key, hal->user);
}

rm_err_t pm_hal_uid_read(const pm_hal_t *hal, uint8_t out[12])
{
    if (!pm_hal_ready(hal) || (hal->ops->uid_read == NULL) || (out == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->uid_read(out, hal->user);
}

rm_err_t pm_hal_rng(const pm_hal_t *hal, uint8_t *buf, size_t len)
{
    if (!pm_hal_ready(hal) || (hal->ops->rng == NULL) || (buf == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->rng(buf, len, hal->user);
}

uint32_t pm_hal_now_ms(const pm_hal_t *hal)
{
    if (!pm_hal_ready(hal) || (hal->ops->now_ms == NULL)) {
        return 0u;
    }
    return hal->ops->now_ms(hal->user);
}

void pm_hal_delay_ms(const pm_hal_t *hal, uint32_t ms)
{
    if (pm_hal_ready(hal) && (hal->ops->delay_ms != NULL)) {
        hal->ops->delay_ms(ms, hal->user);
    }
}

rm_err_t pm_hal_log(const pm_hal_t *hal, const char *msg)
{
    if (!pm_hal_ready(hal) || (hal->ops->log == NULL) || (msg == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->log(msg, hal->user);
}

rm_err_t pm_hal_system_reset(const pm_hal_t *hal)
{
    if (!pm_hal_ready(hal) || (hal->ops->system_reset == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->system_reset(hal->user);
}

bool pm_hal_irq_available(const pm_hal_t *hal)
{
    return pm_hal_ready(hal) && (hal->ops->irq_save != NULL) &&
           (hal->ops->irq_restore != NULL);
}

uint32_t pm_hal_irq_save(const pm_hal_t *hal)
{
    if (!pm_hal_ready(hal) || (hal->ops->irq_save == NULL)) {
        return 0u;
    }
    return hal->ops->irq_save(hal->user);
}

void pm_hal_irq_restore(const pm_hal_t *hal, uint32_t state)
{
    if (pm_hal_ready(hal) && (hal->ops->irq_restore != NULL)) {
        hal->ops->irq_restore(hal->user, state);
    }
}

rm_err_t pm_hal_test_exchange(const pm_hal_t *hal, const uint8_t *tx, size_t tx_len,
                              uint8_t *rx, size_t rx_cap, size_t *rx_len,
                              uint32_t timeout_ms)
{
    if (!pm_hal_ready(hal) || (hal->ops->test_exchange == NULL) ||
        (tx == NULL) || (rx == NULL) || (rx_len == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return hal->ops->test_exchange(tx, tx_len, rx, rx_cap, rx_len, timeout_ms,
                                   hal->user);
}
