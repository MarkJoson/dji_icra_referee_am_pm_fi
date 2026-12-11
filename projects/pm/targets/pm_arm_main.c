#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mock_pm_hal.h"
#include "pm/pm_app.h"
#include "stm32f4xx.h"

void _init(void) {}
void _fini(void) {}

static uint32_t target_irq_save(void *user)
{
    uint32_t state = __get_PRIMASK();
    (void)user;
    __disable_irq();
    return state;
}

static void target_irq_restore(void *user, uint32_t state)
{
    (void)user;
    __set_PRIMASK(state);
}

/* The reference DEBUG queue is drained by a task; on this target the service
 * UART is the consumer.  Each 0xE1..0xEF record is written as its own
 * payload, in arrival order. */
static rm_err_t target_debug_consumer(void *user, uint16_t cmd,
                                      const uint8_t *data, size_t len)
{
    const pm_hal_t *hal = (const pm_hal_t *)user;
    uint8_t frame[2u + PM_CMD_DEBUG_BUF_LEN];

    if (len > PM_CMD_DEBUG_BUF_LEN) {
        return RM_ERR_LEN;
    }
    /* Keep the command ID on the wire so identical payloads for different
     * debug IDs remain distinguishable downstream. */
    frame[0] = (uint8_t)(cmd & 0xFFu);
    frame[1] = (uint8_t)(cmd >> 8);
    if (len != 0u) {
        (void)memcpy(&frame[2], data, len);
    }
    return pm_hal_uart_send(hal, PM_UART_SHELL, frame, len + 2u);
}

int main(void)
{
    static mock_pm_hal_t mock;
    static pm_app_t app;
    static pm_hal_ops_t ops;
    static pm_hal_t hal;
    const pm_hal_t *base;

    mock_pm_hal_init(&mock);
    base = mock_pm_hal_ops(&mock);
    ops = *base->ops;
    ops.irq_save = target_irq_save;
    ops.irq_restore = target_irq_restore;
    hal.ops = &ops;
    hal.user = base->user;

    pm_app_init(&app, &hal);
    (void)pm_app_start(&app);
    pm_commands_set_debug_consumer(&app.commands, target_debug_consumer, &hal);
    for (;;) {
        mock_pm_hal_advance(&mock, 10u);
        (void)pm_app_poll(&app, mock.now_ms);
    }
}
