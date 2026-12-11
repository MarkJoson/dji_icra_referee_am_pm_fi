#ifndef PM_APP_H
#define PM_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_a5.h"
#include "pm/pm_autotest.h"
#include "pm/pm_can_motor.h"
#include "pm/pm_commands.h"
#include "pm/pm_hal.h"
#include "pm/pm_output.h"
#include "pm/pm_params.h"
#include "pm/pm_power_sample.h"
#include "pm/pm_protection.h"
#include "pm/pm_shell.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pm_app {
    const pm_hal_t *hal;
    pm_output_t output;
    pm_power_sample_t power;
    pm_protection_t protection;
    pm_can_motor_t can;
    pm_params_t params;
    pm_shell_t shell;
    pm_autotest_t autotest;
    pm_cmd_ctx_t commands;
    pm_a5_parser_t a5;
    uint32_t last_values_ms;
    uint32_t last_heartbeat_ms;
    uint16_t sample_ticks;
    uint16_t isr_ticks;
    uint8_t latched_mask;
    uint8_t report_pending; /* saturating event count; ISR increments */
    bool comm_lost_prev;
    bool comm_seen;
    bool initialized;
} pm_app_t;

void pm_app_init(pm_app_t *app, const pm_hal_t *hal);
rm_err_t pm_app_start(pm_app_t *app);
rm_err_t pm_app_poll(pm_app_t *app, uint32_t now_ms);

/* Feed one 9-channel ADC scan into power conversion and protection. */
rm_err_t pm_app_on_adc(pm_app_t *app, const uint16_t *samples, size_t count,
                       uint32_t period_ms);

/* Same protection work, safe to call from the ADC DMA interrupt: it never
 * performs the blocking 0x1805/uplink sends.  Every completed frame must be
 * processed here so the fast overcurrent path cannot miss a frame. */
rm_err_t pm_app_on_adc_isr(pm_app_t *app, const uint16_t *samples,
                           size_t count, uint32_t period_ms);

/* One decoded A/B command. */
rm_err_t pm_app_handle_command(pm_app_t *app, uint16_t cmd,
                               const uint8_t *payload, size_t len);
/* One byte of the PM 0xA5 CAN extension stream. */
rm_err_t pm_app_handle_a5_byte(pm_app_t *app, uint8_t byte);
/* Discard a truncated A5 frame so the next stream starts clean. */
void pm_app_reset_a5(pm_app_t *app);
/* Short-circuit EXTI lines. */
rm_err_t pm_app_handle_short(pm_app_t *app, uint16_t line);

#ifdef __cplusplus
}
#endif

#endif /* PM_APP_H */
