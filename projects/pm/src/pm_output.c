#include "pm/pm_output.h"

#include <stdio.h>

static rm_err_t pm_output_write_pin(pm_output_t *out, uint8_t pin, bool level)
{
    return pm_hal_gpio_write(out->hal, PM_GPIO_PORT_B, pin, level);
}

static rm_err_t pm_output_apply_one(pm_output_t *out, unsigned ch, uint8_t state)
{
    bool level = false;
    rm_err_t rc;

    if (ch > 2u) {
        return RM_ERR_PARAM;
    }
    if (state == PM_OUT_ON) {
        rc = pm_output_write_pin(out, (uint8_t)ch, true);
        if (rc == RM_OK) {
            rc = pm_hal_gpio_read(out->hal, PM_GPIO_PORT_B, (uint8_t)ch,
                                  &level);
            if ((rc == RM_OK) && !level) {
                rc = RM_ERR_IO;
            }
            out->state[ch] = (rc == RM_OK && level) ? 1u : 0u;
        }
        return rc;
    }
    if (state == PM_OUT_OFF) {
        rc = pm_output_write_pin(out, (uint8_t)ch, false);
        if (rc == RM_OK) {
            rc = pm_hal_gpio_read(out->hal, PM_GPIO_PORT_B, (uint8_t)ch,
                                  &level);
            if ((rc == RM_OK) && level) {
                rc = RM_ERR_IO;
            }
            out->state[ch] = level ? 1u : 0u;
        }
        return rc;
    }
    return RM_OK; /* 0 and unknown values are ignored, matching firmware. */
}

rm_err_t pm_output_init(pm_output_t *out, const pm_hal_t *hal)
{
    rm_err_t rc = RM_OK;
    rm_err_t one;
    unsigned i;

    if ((out == NULL) || (hal == NULL)) {
        return RM_ERR_PARAM;
    }
    out->hal = hal;
    for (i = 0u; i < 3u; ++i) {
        bool level = false;

        one = pm_output_write_pin(out, (uint8_t)i, false);
        if (one == RM_OK) {
            one = pm_hal_gpio_read(hal, PM_GPIO_PORT_B, (uint8_t)i, &level);
        }
        if ((one == RM_OK) && level) {
            one = RM_ERR_IO; /* write acknowledged but the pin is still high */
        }
        out->state[i] = (one == RM_OK) ? (uint8_t)0u : (uint8_t)1u;
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    /* Reference startup sequence also drives PB10 high. */
    {
        bool level = false;

        one = pm_output_write_pin(out, PM_GPIO_PIN_B10, true);
        if (one == RM_OK) {
            one = pm_hal_gpio_read(hal, PM_GPIO_PORT_B, PM_GPIO_PIN_B10,
                                   &level);
        }
        if ((one == RM_OK) && !level) {
            one = RM_ERR_IO;
        }
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    return rc;
}

rm_err_t pm_output_set(pm_output_t *out, uint8_t ch, uint8_t state)
{
    rm_err_t rc = RM_OK;
    unsigned i;

    if (out == NULL) {
        return RM_ERR_PARAM;
    }
    if (ch == PM_OUT_ALL) {
        for (i = 0u; i < 3u; ++i) {
            rm_err_t one = pm_output_apply_one(out, i, state);
            if ((one != RM_OK) && (rc == RM_OK)) {
                rc = one;
            }
        }
        return rc;
    }
    if (ch == PM_OUT_CHANNEL4) {
        /* Channel 4 drives PB10 only; it has no status bit in 0x1803. */
        bool level = false;
        bool want;

        if ((state != PM_OUT_ON) && (state != PM_OUT_OFF)) {
            return RM_OK;
        }
        want = (state == PM_OUT_ON);
        rc = pm_output_write_pin(out, PM_GPIO_PIN_B10, want);
        if (rc == RM_OK) {
            rc = pm_hal_gpio_read(out->hal, PM_GPIO_PORT_B, PM_GPIO_PIN_B10,
                                  &level);
            if ((rc == RM_OK) && (level != want)) {
                rc = RM_ERR_IO;
            }
        }
        return rc;
    }
    return pm_output_apply_one(out, ch, state);
}

rm_err_t pm_output_all_off(pm_output_t *out)
{
    return pm_output_set(out, PM_OUT_ALL, PM_OUT_OFF);
}

rm_err_t pm_output_force_off(pm_output_t *out, unsigned ch)
{
    if (out == NULL) {
        return RM_ERR_PARAM;
    }
    if (ch < 3u) {
        return pm_output_apply_one(out, ch, PM_OUT_OFF);
    }
    if (ch == PM_OUT_ALL) {
        return pm_output_all_off(out);
    }
    return RM_ERR_PARAM;
}

uint8_t pm_output_state(const pm_output_t *out, unsigned ch)
{
    bool level = false;

    if ((out == NULL) || (ch > 2u)) {
        return 0u;
    }
    /* 0x1803 reports the pin, not a stale software shadow.  If the HAL cannot
     * read it, fall back to the last successfully written state. */
    if ((out->hal != NULL) &&
        (pm_hal_gpio_read(out->hal, PM_GPIO_PORT_B, (uint8_t)ch, &level) ==
         RM_OK)) {
        return level ? 1u : 0u;
    }
    /* A failed readback is not a confirmation of the cached "on" state. */
    return 0u;
}

rm_err_t pm_output_read_state(const pm_output_t *out, unsigned ch,
                              uint8_t *state)
{
    bool level = false;
    rm_err_t rc;

    if ((out == NULL) || (state == NULL) || (ch > 2u) || (out->hal == NULL)) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_gpio_read(out->hal, PM_GPIO_PORT_B, (uint8_t)ch, &level);
    if (rc != RM_OK) {
        return rc;
    }
    *state = level ? 1u : 0u;
    return RM_OK;
}

uint32_t pm_output_status_mask(const pm_output_t *out)
{
    uint32_t mask = 0u;

    if (out == NULL) {
        return 0u;
    }
    if (out->state[0] != 0u) {
        mask |= 0x01u;
    }
    if (out->state[1] != 0u) {
        mask |= 0x02u;
    }
    if (out->state[2] != 0u) {
        mask |= 0x04u;
    }
    return mask;
}

rm_err_t pm_output_trigger(pm_output_t *out, unsigned ch)
{
    char msg[PM_HAL_LOG_MAX];
    uint16_t line;

    if (out == NULL) {
        return RM_ERR_PARAM;
    }
    switch (ch) {
    case 0u:
        (void)snprintf(msg, sizeof(msg), "CHASSIS has been trigger!\r\n");
        line = PM_EXTI_CHASSIS;
        break;
    case 1u:
        (void)snprintf(msg, sizeof(msg), "GIMBAL has been trigger!\r\n");
        line = PM_EXTI_GIMBAL;
        break;
    case 2u:
        (void)snprintf(msg, sizeof(msg), "SHOOTER has been trigger!\r\n");
        line = PM_EXTI_SHOOTER;
        break;
    default:
        return RM_ERR_PARAM;
    }
    (void)pm_hal_log(out->hal, msg);
    return pm_hal_exti_trigger(out->hal, line);
}
