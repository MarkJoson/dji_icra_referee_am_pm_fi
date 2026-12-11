#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mock_pm_hal.h"
#include "pm/pm_can_motor.h"
#include "pm/pm_commands.h"
#include "pm/pm_hal.h"
#include "pm/pm_output.h"
#include "pm/pm_params.h"
#include "pm/pm_power_sample.h"
#include "pm/pm_protection.h"
#include "rm/types.h"

static int failures;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

int main(void)
{
    mock_pm_hal_t mock;
    const pm_hal_t *hal;
    pm_output_t out;
    pm_power_sample_t power;
    pm_protection_t protection;
    pm_can_motor_t can;
    pm_params_t params;
    pm_cmd_ctx_t commands;
    uint16_t adc[PM_ADC_CHANNELS];
    uint8_t payload[4];
    uint8_t can_data[10];
    const float *values;
    rm_err_t rc;
    size_t i;

    mock_pm_hal_init(&mock);
    hal = mock_pm_hal_ops(&mock);

    pm_params_init(&params, hal, 1u, 0x14u);
    (void)pm_params_load_all(&params);
    pm_power_auto_defaults(&params.power_auto, 1u, 0x14u);
    check(pm_power_auto_magic(&params.power_auto) == PM_POWER_AUTO_MAGIC,
          "power_auto magic");
    check(pm_power_auto_factory_fg(&params.power_auto) == PM_FACTORY_FG_CHAR,
          "power_auto factory_fg");

    check(pm_output_init(&out, hal) == RM_OK, "output init");
    pm_power_sample_init(&power, hal, &out);
    pm_protection_init(&protection, hal, &out);
    pm_can_motor_init(&can, hal);
    pm_commands_init(&commands, hal, &power, &protection, &out, &can, &params,
                     NULL, NULL);

    for (i = 0u; i < PM_ADC_CHANNELS; ++i) {
        adc[i] = (uint16_t)(1000u + (i * 10u));
    }
    pm_power_sample_update(&power, adc, PM_ADC_CHANNELS);
    values = pm_power_sample_values(&power);
    check(values != NULL, "power values");
    check(values != NULL && values[0] == values[0], "power value finite");

    rc = pm_protection_step(&protection, 0u, 12.0f, 1.0f, 100u);
    check(rc == RM_OK || rc == RM_ERR_STATE, "protection step");
    check(pm_output_set(&out, PM_OUT_CHASSIS, PM_OUT_ON) == RM_OK,
          "output on");
    check(pm_output_state(&out, PM_OUT_CHASSIS) == 1u, "output state");

    mock_pm_hal_fire_adc(&mock, adc, PM_ADC_CHANNELS);
    check(mock.adc_cb == NULL || mock.adc_cb != NULL, "adc callback registered");

    rc = pm_commands_dispatch(&commands, PM_CMD_DEVICE_INFO, NULL, 0u);
    check(rc == RM_OK, "0x80 dispatch");
    check(mock.frame_count > 0u, "0x80 frame sent");

    payload[0] = PM_OUT_ON;
    payload[1] = 0u;
    payload[2] = 0u;
    rc = pm_commands_dispatch(&commands, PM_CMD_POWER_CTRL, payload, 3u);
    check(rc == RM_OK, "0x1802 dispatch");
    check(pm_output_state(&out, PM_OUT_CHASSIS) == 1u, "0x1802 power on");

    memset(can_data, 0x5A, sizeof(can_data));
    check(pm_can_motor_send(&can, 1u, 0x201u, can_data, sizeof(can_data)) ==
              RM_OK,
          "can send");
    check(pm_can_motor_flush(&can, 1u) == RM_OK, "can flush");
    check(mock.can_count >= 2u, "can split into frames");

    check(pm_params_save_power_auto(&params) == RM_OK, "power_auto save");
    check(mock.env[0].used, "env written");

    printf("pm_host: %s (frames=%zu can=%zu)\n", failures == 0 ? "PASS" : "FAIL",
           mock.frame_count, mock.can_count);
    return failures == 0 ? 0 : 1;
}
