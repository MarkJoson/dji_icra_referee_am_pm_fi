/* PM vertical-slice unit tests (single translation unit so both the CMake
 * per-file test driver and the manual `gcc tests/unit/test_pm_*.c` link
 * produce exactly one executable). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
#include "rm/core/endian.h"
#include "rm/crypto/sha256.h"

static int g_failures;
static int g_checks;

#define CHECK(cond)                                                            \
    do {                                                                       \
        g_checks++;                                                            \
        if (!(cond)) {                                                         \
            g_failures++;                                                      \
            (void)printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                      \
    } while (0)

#define CHECK_NEAR(actual, expected, eps)                                      \
    do {                                                                       \
        float a_ = (float)(actual);                                            \
        float e_ = (float)(expected);                                          \
        g_checks++;                                                            \
        if (!((a_ > (e_ - (eps))) && (a_ < (e_ + (eps))))) {                   \
            g_failures++;                                                      \
            (void)printf("FAIL %s:%d: %s=%.6f expected %.6f\n", __FILE__,      \
                         __LINE__, #actual, (double)a_, (double)e_);           \
        }                                                                      \
    } while (0)

#define MOCK_ENV_MAX 8
#define MOCK_ENV_KEY_MAX 24
#define MOCK_ENV_VAL_MAX 160

typedef struct mock_env {
    char key[MOCK_ENV_KEY_MAX];
    uint8_t value[MOCK_ENV_VAL_MAX];
    size_t len;
    bool used;
} mock_env_t;

typedef struct mock_hal {
    mock_env_t env[MOCK_ENV_MAX];
    uint32_t now_ms;
    uint32_t delayed_ms;
    int can_calls;
    uint8_t can_bus[8];
    uint32_t can_id[8];
    uint8_t can_data[8][8];
    uint8_t can_len[8];
    int ext_calls;
    uint8_t ext_data[8][PM_A5_MAX_FRAME];
    size_t ext_len[8];
    int frame_calls;
    rm_addr_t frame_receiver[8];
    uint16_t frame_cmd[8];
    uint8_t frame_payload[8][256];
    size_t frame_len[8];
    int uart_calls;
    uint8_t uart_port[4];
    uint8_t uart_data[4][128];
    size_t uart_len[4];
    int gpio_calls;
    uint8_t gpio_pin[16];
    bool gpio_level[16];
    uint16_t exti_pending;
    uint16_t exti_cleared;
    uint16_t exti_enabled;
    bool fail_env_set;
    pm_protection_t *env_short_prot;
    uint16_t exti_triggered;
    int log_calls;
    char log_text[8][128];
    bool reset_called;
    int exchange_calls;
    uint8_t uid[12];
} mock_hal_t;

static mock_hal_t g_mock;

static mock_env_t *mock_env_find(mock_hal_t *m, const char *key)
{
    size_t i;

    for (i = 0u; i < MOCK_ENV_MAX; ++i) {
        if (m->env[i].used && (strncmp(m->env[i].key, key, MOCK_ENV_KEY_MAX) == 0)) {
            return &m->env[i];
        }
    }
    return NULL;
}

static void mock_env_set_raw(mock_hal_t *m, const char *key, const void *data,
                             size_t len)
{
    mock_env_t *slot = mock_env_find(m, key);
    size_t i;

    if (slot == NULL) {
        for (i = 0u; i < MOCK_ENV_MAX; ++i) {
            if (!m->env[i].used) {
                slot = &m->env[i];
                break;
            }
        }
    }
    if ((slot == NULL) || (len > MOCK_ENV_VAL_MAX)) {
        return;
    }
    slot->used = true;
    (void)snprintf(slot->key, sizeof(slot->key), "%s", key);
    (void)memcpy(slot->value, data, len);
    slot->len = len;
}

static rm_err_t mock_env_get(const char *key, void *buf, size_t cap,
                             size_t *out_len, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    mock_env_t *slot = mock_env_find(m, key);
    size_t copy;

    if (slot == NULL) {
        *out_len = 0u;
        return RM_ERR_NOT_FOUND;
    }
    copy = slot->len;
    if (copy > cap) {
        copy = cap;
    }
    (void)memcpy(buf, slot->value, copy);
    *out_len = copy;
    return RM_OK;
}

static rm_err_t mock_env_set(const char *key, const void *buf, size_t len,
                             void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    if (m->fail_env_set) {
        if (m->env_short_prot != NULL) {
            (void)pm_protection_handle_short(m->env_short_prot,
                                             PM_EXTI_CHASSIS);
        }
        return RM_ERR_IO;
    }
    mock_env_set_raw(m, key, buf, len);
    return RM_OK;
}

static rm_err_t mock_env_erase(const char *key, void *user)
{
    mock_env_t *slot = mock_env_find((mock_hal_t *)user, key);

    if (slot != NULL) {
        slot->used = false;
    }
    return RM_OK;
}

static rm_err_t mock_gpio_write(uint8_t port, uint8_t pin, bool level, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    (void)port;
    if (pin < 16u) {
        m->gpio_pin[pin] = pin;
        m->gpio_level[pin] = level;
        m->gpio_calls++;
    }
    return RM_OK;
}

static rm_err_t mock_gpio_read(uint8_t port, uint8_t pin, bool *level, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    (void)port;
    *level = (pin < 16u) ? m->gpio_level[pin] : false;
    return RM_OK;
}

static rm_err_t mock_gpio_toggle(uint8_t port, uint8_t pin, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    (void)port;
    if (pin < 16u) {
        m->gpio_level[pin] = !m->gpio_level[pin];
        m->gpio_calls++;
    }
    return RM_OK;
}

static bool mock_exti_pending(uint16_t mask, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    return (m->exti_pending & mask) != 0u;
}

static rm_err_t mock_exti_clear(uint16_t mask, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    m->exti_cleared |= mask;
    m->exti_pending &= (uint16_t)~mask;
    return RM_OK;
}

static rm_err_t mock_exti_trigger(uint16_t mask, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    m->exti_triggered |= mask;
    return RM_OK;
}

static rm_err_t mock_exti_enable(uint16_t mask, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    m->exti_enabled |= mask;
    return RM_OK;
}

static rm_err_t mock_can_send(uint8_t bus, uint32_t id, const uint8_t *data,
                              uint8_t len, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    int idx = m->can_calls;

    if ((idx < 8) && (len <= 8u)) {
        m->can_bus[idx] = bus;
        m->can_id[idx] = id;
        m->can_len[idx] = len;
        (void)memcpy(m->can_data[idx], data, len);
    }
    m->can_calls++;
    return RM_OK;
}

static rm_err_t mock_can_ext_send(const uint8_t *data, size_t len, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    int idx = m->ext_calls;

    if ((idx < 8) && (len <= PM_A5_MAX_FRAME)) {
        (void)memcpy(m->ext_data[idx], data, len);
        m->ext_len[idx] = len;
    }
    m->ext_calls++;
    return RM_OK;
}

static rm_err_t mock_frame_send(rm_addr_t receiver, uint16_t cmd,
                                const uint8_t *payload, size_t len, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    int idx = m->frame_calls;

    if ((idx < 8) && (len <= 256u)) {
        m->frame_receiver[idx] = receiver;
        m->frame_cmd[idx] = cmd;
        m->frame_len[idx] = len;
        if (len != 0u) {
            (void)memcpy(m->frame_payload[idx], payload, len);
        }
    }
    m->frame_calls++;
    return RM_OK;
}

static rm_err_t mock_uart_send(uint8_t port, const uint8_t *data, size_t len,
                               void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    int idx = m->uart_calls;

    if ((idx < 4) && (len <= 128u)) {
        m->uart_port[idx] = port;
        m->uart_len[idx] = len;
        (void)memcpy(m->uart_data[idx], data, len);
    }
    m->uart_calls++;
    return RM_OK;
}

static rm_err_t mock_uid_read(uint8_t out[12], void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    (void)memcpy(out, m->uid, 12u);
    return RM_OK;
}

static rm_err_t mock_rng(uint8_t *buf, size_t len, void *user)
{
    size_t i;

    (void)user;
    for (i = 0u; i < len; ++i) {
        buf[i] = (uint8_t)(0x40u + i);
    }
    return RM_OK;
}

static uint32_t mock_now(void *user)
{
    return ((mock_hal_t *)user)->now_ms;
}

static void mock_delay(uint32_t ms, void *user)
{
    ((mock_hal_t *)user)->delayed_ms += ms;
}

static rm_err_t mock_log(const char *msg, void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;
    int idx = m->log_calls;

    if ((idx < 8) && (msg != NULL)) {
        (void)snprintf(m->log_text[idx], sizeof(m->log_text[idx]), "%s", msg);
    }
    m->log_calls++;
    return RM_OK;
}

static rm_err_t mock_reset(void *user)
{
    ((mock_hal_t *)user)->reset_called = true;
    return RM_OK;
}

static rm_err_t mock_exchange(const uint8_t *tx, size_t tx_len, uint8_t *rx,
                              size_t rx_cap, size_t *rx_len, uint32_t timeout_ms,
                              void *user)
{
    mock_hal_t *m = (mock_hal_t *)user;

    m->exchange_calls++;
    if (rx_cap < 1u) {
        *rx_len = 0u;
        return RM_ERR_LEN;
    }
    if (rx_cap < tx_len) return RM_ERR_LEN;
    if (timeout_ms == 1u) {
        rx[0] = 40;
        *rx_len = 1;
    } else {
        memcpy(rx, tx, tx_len);
        *rx_len = timeout_ms == 2u ? tx_len - 1u : tx_len;
    }
    return RM_OK;
}

static uint32_t mock_irq_save(void *user)
{
    (void)user;
    return 0u;
}

static void mock_irq_restore(void *user, uint32_t state)
{
    (void)user;
    (void)state;
}

static const pm_hal_ops_t g_mock_ops = {
    NULL,
    NULL,
    mock_gpio_write,
    mock_gpio_read,
    mock_gpio_toggle,
    mock_exti_pending,
    mock_exti_clear,
    mock_exti_trigger,
    mock_exti_enable,
    mock_can_send,
    mock_can_ext_send,
    mock_frame_send,
    mock_uart_send,
    mock_env_get,
    mock_env_set,
    mock_env_erase,
    mock_uid_read,
    mock_rng,
    mock_now,
    mock_delay,
    mock_log,
    mock_reset,
    mock_irq_save,
    mock_irq_restore,
    mock_exchange
};

static void mock_reset_all(void)
{
    (void)memset(&g_mock, 0, sizeof(g_mock));
    (void)memset(g_mock.uid, 0x11, sizeof(g_mock.uid));
    /* Active-low short inputs idle high. */
    g_mock.gpio_level[12] = true;
    g_mock.gpio_level[13] = true;
    g_mock.gpio_level[14] = true;
}

static void test_power_conversion_and_average(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint16_t adc[PM_ADC_CHANNELS] = {1000u, 1000u, 1000u, 1000u, 1000u,
                                     1000u, 1000u, 1000u, 1000u};
    const float *values;
    unsigned i;

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_power_sample_init(&ps, &hal, &out);
    values = pm_power_sample_values(&ps);

    for (i = 0u; i < 12u; ++i) {
        pm_power_sample_update(&ps, adc, PM_ADC_CHANNELS);
    }
    CHECK_NEAR(values[0], 8.06f, 0.02f);  /* averaged current ch0 */
    CHECK_NEAR(values[1], 8.86f, 0.02f);  /* voltage ch0 */
    CHECK_NEAR(values[2], 81.3f, 0.2f);  /* instantaneous current ch0 (big-current pair) */
    CHECK_NEAR(values[6], 8.06f, 0.02f);
    CHECK_NEAR(values[7], 8.86f, 0.02f);

    /* 10-point moving average: one 2000 sample replaces the oldest 1000. */
    adc[0] = 2000u;
    pm_power_sample_update(&ps, adc, PM_ADC_CHANNELS);
    CHECK(ps.avg[0].sum == 11000u);
    CHECK_NEAR(values[0], 1100.0f * 0.00806f, 0.02f);
}

static void test_power_overcurrent_and_calibration(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint16_t adc[PM_ADC_CHANNELS] = {0u};
    pm_power_calib_t cal;

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_power_sample_init(&ps, &hal, &out);

    cal = ps.cal[0];
    cal.current_scale = 1.0f;
    cal.current_bias = 0.0f;
    cal.big_current_scale = 1.0f;
    cal.big_current_bias = 0.0f;
    CHECK(pm_power_sample_set_calib(&ps, 0u, &cal) == RM_OK);
    CHECK(pm_power_sample_set_overcurrent(&ps, 0u, 0.0f, 0.0f, 50.0f) == RM_OK);
    adc[6] = 10u; /* 10 A -> cubic 1000 > 50 */
    pm_power_sample_update(&ps, adc, PM_ADC_CHANNELS);
    CHECK(pm_power_sample_is_latched(&ps, 0u));
    CHECK(g_mock.gpio_level[PM_GPIO_PIN_B0] == false);
    CHECK(g_mock.log_calls >= 1);
    CHECK(strstr(g_mock.log_text[0], "overload") != NULL);

    /* Default fast-current constants (0 / 15 / 1e8) do not latch a 10 A input. */
    pm_power_sample_init(&ps, &hal, &out);
    adc[6] = 10u;
    pm_power_sample_update(&ps, adc, PM_ADC_CHANNELS);
    CHECK(!pm_power_sample_is_latched(&ps, 0u));

    /* Two-point calibration: refs 0 and 1000, samples 0 and 10 -> 0.01/0.0. */
    ps.avg[0].average = 0.0f;
    CHECK(pm_power_calib_sample(&ps, 0u, 0.0f) == RM_OK);
    ps.avg[0].average = 1000.0f;
    CHECK(pm_power_calib_sample(&ps, 0u, 10.0f) == RM_OK);
    CHECK(pm_power_calib_calc(&ps, 0u) == RM_OK);
    CHECK_NEAR(ps.cal[0].current_scale, 0.01f, 1.0e-6f);
    CHECK_NEAR(ps.cal[0].current_bias, 0.0f, 1.0e-6f);

    /* Span guard: ADC span 10 / current span 0.1 is below 50 / 3. */
    ps.avg[0].average = 0.0f;
    CHECK(pm_power_calib_sample(&ps, 0u, 0.0f) == RM_OK);
    ps.avg[0].average = 10.0f;
    CHECK(pm_power_calib_sample(&ps, 0u, 0.1f) == RM_OK);
    CHECK(pm_power_calib_calc(&ps, 0u) == RM_ERR_PARAM);
    CHECK_NEAR(ps.cal[0].current_scale, 0.01f, 1.0e-6f);
}

static void test_repeated_on_keeps_integral(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_protection_t prot;
    pm_can_motor_t can;
    pm_params_t params;
    pm_cmd_ctx_t ctx;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint16_t adc[PM_ADC_CHANNELS] = {0u};
    uint8_t payload[3] = {PM_OUT_ON, 0u, 0u};
    float before;
    unsigned i;

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_power_sample_init(&ps, &hal, &out);
    pm_protection_init(&prot, &hal, &out);
    pm_can_motor_init(&can, &hal);
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    pm_commands_init(&ctx, &hal, &ps, &prot, &out, &can, &params, NULL, NULL);

    adc[6] = 1000u;
    for (i = 0u; i < 100u; ++i) {
        (void)pm_power_sample_update(&ps, adc, PM_ADC_CHANNELS);
    }
    before = ps.overcurrent[0].value;
    CHECK(before > 0.0f);
    CHECK(!pm_power_sample_is_latched(&ps, 0u));

    /* Repeated ON before the first trip must keep the accumulated integral. */
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, payload, 3u) == RM_OK);
    CHECK(ps.overcurrent[0].value == before);
    CHECK(!pm_power_sample_is_latched(&ps, 0u));

    /* A short-circuit latch alone must not clear the untriggered fast
     * integral. */
    prot.ch[0].latched = 1u;
    prot.ch[0].shorted = 1u;
    ps.overcurrent[0].value = 456.0f;
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, payload, 3u) == RM_OK);
    CHECK(ps.overcurrent[0].value == 456.0f);

    /* ON after a real fast latch clears the integral and allows recovery. */
    ps.overcurrent[0].latched = 1u;
    ps.overcurrent[0].value = 123.0f;
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, payload, 3u) == RM_OK);
    CHECK(!pm_power_sample_is_latched(&ps, 0u));
    CHECK(ps.overcurrent[0].value == 0.0f);
}

static void test_protection_integration_latch_and_watchdog(void)
{
    pm_output_t out;
    pm_protection_t prot;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    unsigned window;
    unsigned call;
    unsigned i;

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);
    CHECK(pm_protection_configure(&prot, 0u, 80, 60) == RM_OK);

    for (call = 0u; call < 5u; ++call) {
        CHECK(pm_protection_step(&prot, 0u, 100.0f, 1.0f, 20u) == RM_OK);
    }
    CHECK_NEAR(prot.ch[0].average_power, 100.0f, 0.01f);
    CHECK_NEAR(prot.ch[0].budget, 58.0f, 0.01f);

    for (window = 1u; window < 30u; ++window) {
        for (call = 0u; call < 5u; ++call) {
            (void)pm_protection_step(&prot, 0u, 100.0f, 1.0f, 20u);
        }
    }
    CHECK(pm_protection_is_latched(&prot, 0u));
    CHECK(pm_protection_overcurrent_count(&prot, 0u) == 1u);
    CHECK(out.state[0] == 0u);

    /* Recovery: zero load pulls the budget back to the low threshold. */
    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);
    CHECK(pm_protection_configure(&prot, 1u, 80, 60) == RM_OK);
    prot.ch[1].budget = 50.0f;
    for (i = 0u; i < 15u; ++i) {
        (void)pm_protection_step(&prot, 1u, 0.0f, 0.0f, 20u);
    }
    CHECK_NEAR(prot.ch[1].budget, 60.0f, 0.01f);

    /* 2500 ms communication watchdog. */
    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);
    prot.last_rx_ms = 0u;
    CHECK(pm_protection_comm_tick(&prot, 2499u, false) == RM_OK);
    CHECK(pm_protection_comm_tick(&prot, 2501u, false) == RM_ERR_TIMEOUT);
    CHECK(prot.comm_lost);
    /* The shutdown edge runs once; later expired polls do not repeat it. */
    CHECK(pm_protection_comm_tick(&prot, 2501u, false) == RM_OK);
    CHECK(out.state[0] == 0u);

    /* ON during comm loss must not bypass the forced shutdown. */
    {
        pm_power_sample_t ps;
        pm_cmd_ctx_t ctx;
        uint8_t on[PM_POWER_CHANNELS] = {PM_OUT_ON, PM_OUT_OFF, PM_OUT_OFF};

        pm_power_sample_init(&ps, &hal, &out);
        pm_commands_init(&ctx, &hal, &ps, &prot, &out, NULL, NULL, NULL,
                         NULL);
        CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, on,
                                   sizeof(on)) == RM_ERR_STATE);
        CHECK(out.state[0] == 0u);
        CHECK(pm_protection_comm_tick(&prot, 2502u, true) == RM_OK);
        CHECK(!prot.comm_lost);
        CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, on,
                                   sizeof(on)) == RM_OK);
        CHECK(out.state[0] == 1u);
    }

    /* A heartbeat timestamp newer than the poll's time sample (or a wrap)
     * must not underflow into a false timeout. */
    prot.comm_lost = false;
    prot.last_rx_ms = 101u;
    CHECK(pm_protection_comm_tick(&prot, 100u, false) == RM_OK);
    prot.last_rx_ms = 0xFFFFFFF0u;
    CHECK(pm_protection_comm_tick(&prot, 0x10u, false) == RM_OK);
    prot.last_rx_ms = 0u;
    CHECK(pm_protection_comm_tick(&prot, 2600u, false) == RM_ERR_TIMEOUT);
}

static void test_protection_short_priority(void)
{
    pm_output_t out;
    pm_protection_t prot;
    pm_hal_t hal = {&g_mock_ops, &g_mock};

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);

    /* Shooter has priority over Chassis when both lines are pending. */
    g_mock.exti_pending = PM_EXTI_SHOOTER | PM_EXTI_CHASSIS;
    CHECK(pm_protection_short_exti(&prot) == RM_OK);
    CHECK(pm_protection_short_reason(&prot) == 4u);
    CHECK(pm_protection_is_shorted(&prot, 2u));
    CHECK(pm_protection_is_shorted(&prot, 0u));
    CHECK(prot.ch[2].reason == 4u);
    CHECK(prot.ch[0].reason == 1u);
    CHECK(pm_protection_short_count(&prot, 2u) == 1u);
    CHECK(pm_protection_short_count(&prot, 0u) == 1u);
    CHECK((g_mock.exti_cleared & (PM_EXTI_SHOOTER | PM_EXTI_CHASSIS)) != 0u);
    CHECK(g_mock.gpio_level[PM_GPIO_PIN_B2] == false);
    CHECK(g_mock.log_calls == 2);

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);
    CHECK(pm_protection_handle_short(&prot, PM_EXTI_GIMBAL) == RM_OK);
    CHECK(pm_protection_short_reason(&prot) == 2u);
    CHECK(pm_protection_is_shorted(&prot, 1u));

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_protection_init(&prot, &hal, &out);
    CHECK(pm_protection_handle_short(&prot, PM_EXTI_CHASSIS) == RM_OK);
    CHECK(pm_protection_short_reason(&prot) == 1u);
    CHECK(pm_protection_is_shorted(&prot, 0u));
}

static void test_params_power_auto_layout(void)
{
    pm_params_t params;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    const pm_power_auto_t *pa;
    mock_env_t *saved;
    unsigned i;
    static const float expected[6] = {80.0f, 60.0f, 80.0f, 60.0f, 80.0f, 60.0f};

    mock_reset_all();
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    CHECK(pm_params_load_all(&params) == RM_OK);
    pa = &params.power_auto;

    CHECK(sizeof(*pa) == 0x25u);
    CHECK(pm_power_auto_addr0(pa) == 0x0F000801u);
    CHECK(pm_power_auto_addr1(pa) == 0x1234u);
    CHECK(pm_power_auto_magic(pa) == 0xA5u);
    CHECK(pa->raw[0x21] == 1u);
    CHECK(pa->raw[0x24] == 0x24u);
    for (i = 0u; i < 6u; ++i) {
        CHECK_NEAR(pm_power_auto_param(pa, i), expected[i], 0.001f);
    }
    saved = mock_env_find(&g_mock, "power_auto");
    CHECK(saved != NULL);
    CHECK(saved != NULL && saved->len == 0x25u);
    CHECK(mock_env_find(&g_mock, "ch0") != NULL);
    CHECK(mock_env_find(&g_mock, "ch1") != NULL);
    CHECK(mock_env_find(&g_mock, "ch2") != NULL);
    CHECK(params.cal[0].current_scale > 0.008f);
    CHECK_NEAR(params.cal[0].current_scale, 0.00806f, 1.0e-6f);

    /* Corrupt magic and factory byte: repaired with defaults and backup flag. */
    mock_reset_all();
    {
        uint8_t blob[PM_POWER_AUTO_SIZE];
        (void)memset(blob, 0, sizeof(blob));
        rm_put_le32(&blob[0], 0xDEADBEEFu);
        rm_put_le32(&blob[4], 0x00000001u);
        blob[0x22] = 0x00u;
        blob[0x24] = 'X';
        mock_env_set_raw(&g_mock, "power_auto", blob, sizeof(blob));
    }
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    CHECK(pm_params_load_power_auto(&params) == RM_OK);
    pa = &params.power_auto;
    CHECK(pm_power_auto_magic(pa) == 0xA5u);
    CHECK(pm_power_auto_addr0(pa) == 0x0F000801u);
    CHECK(pm_power_auto_addr1(pa) == 0x1234u);
    CHECK(pa->raw[0x24] == 0x24u);
    CHECK(pa->raw[0x23] == 1u);
    CHECK_NEAR(pm_power_auto_param(pa, 0u), 80.0f, 0.001f);
    CHECK_NEAR(pm_power_auto_param(pa, 1u), 60.0f, 0.001f);
}

static void test_command_length_rejection(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_protection_t prot;
    pm_can_motor_t can;
    pm_params_t params;
    pm_autotest_t at;
    pm_cmd_ctx_t ctx;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t payload[64];
    size_t count = 0u;
    const pm_cmd_entry_t *table;
    unsigned i;

    mock_reset_all();
    (void)memset(payload, 0, sizeof(payload));
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_power_sample_init(&ps, &hal, &out);
    pm_protection_init(&prot, &hal, &out);
    pm_can_motor_init(&can, &hal);
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    pm_autotest_init(&at, &hal);
    pm_commands_init(&ctx, &hal, &ps, &prot, &out, &can, &params, NULL, &at);

    table = pm_commands_table(&count);
    CHECK(table != NULL);
    CHECK(count == 31u);
    for (i = 0u; i < count; ++i) {
        if (table[i].cmd == PM_CMD_THRESHOLD) {
            CHECK(table[i].min_len == 0x18u);
        }
    }

    CHECK(pm_commands_dispatch(&ctx, PM_CMD_CAN_RAW, payload, 5u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, payload, 2u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_CALIB_APPLY, payload, 10u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_THRESHOLD, payload, 23u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_THRESHOLD_ONE, payload, 4u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_CAN_FORWARD, payload, 1u) == RM_ERR_LEN);
    CHECK(pm_commands_dispatch(&ctx, 0x1234u, payload, 0u) == RM_ERR_NOT_FOUND);
    CHECK(pm_commands_error_code(RM_ERR_NOT_FOUND) == 1u);
    CHECK(pm_commands_error_code(RM_ERR_LEN) == 4u);
}

static void test_command_behaviour(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_protection_t prot;
    pm_can_motor_t can;
    pm_params_t params;
    pm_autotest_t at;
    pm_cmd_ctx_t ctx;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t payload[64];
    uint8_t feedback[PM_CAN_FEEDBACK_LEN] = {1u, 2u, 3u, 4u, 5u,
                                             6u, 7u, 8u, 9u, 10u};
    mock_reset_all();
    (void)memset(payload, 0, sizeof(payload));
    pm_output_init(&out, &hal);
    pm_power_sample_init(&ps, &hal, &out);
    pm_protection_init(&prot, &hal, &out);
    pm_can_motor_init(&can, &hal);
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    (void)pm_params_load_all(&params);
    pm_autotest_init(&at, &hal);
    pm_commands_init(&ctx, &hal, &ps, &prot, &out, &can, &params, NULL, &at);

    /* 0x1802: ON/OFF/OFF -> 0x1803 {2,1,1}. */
    payload[0] = 2u;
    payload[1] = 1u;
    payload[2] = 0u;
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_POWER_CTRL, payload, 3u) == RM_OK);
    CHECK(out.state[0] == 1u);
    CHECK(out.state[1] == 0u);
    /* A recovery/ON must re-arm the short-circuit line masked by the ISR. */
    CHECK((g_mock.exti_enabled & PM_EXTI_CHASSIS) != 0u);
    /* 0x1803 is emitted by the POWER loop, not inside the command. */
    CHECK(g_mock.frame_calls == 0);
    CHECK(ctx.state.status_pending == 1u);
    CHECK(pm_commands_send_1803(&ctx) == RM_OK);
    CHECK(g_mock.frame_calls == 1);
    CHECK(g_mock.frame_cmd[0] == PM_CMD_POWER_STATUS);
    CHECK(g_mock.frame_len[0] == 3u);
    CHECK(g_mock.frame_payload[0][0] == 2u);
    CHECK(g_mock.frame_payload[0][1] == 1u);

    /* 0x1805: voltage, current, power and budget for each channel. */
    prot.ch[0].voltage = 24.0f;
    prot.ch[0].current = 2.5f;
    prot.ch[0].average_power = 60.0f;
    prot.ch[0].budget = 73.0f;
    CHECK(pm_commands_send_1805(&ctx) == RM_OK);
    CHECK(g_mock.frame_cmd[1] == PM_CMD_POWER_VALUES);
    CHECK(g_mock.frame_len[1] == 0x30u);
    CHECK(rm_get_le_f32(&g_mock.frame_payload[1][0]) == 24.0f);
    CHECK(rm_get_le_f32(&g_mock.frame_payload[1][4]) == 2.5f);
    CHECK(rm_get_le_f32(&g_mock.frame_payload[1][8]) == 60.0f);
    CHECK(rm_get_le_f32(&g_mock.frame_payload[1][12]) == 73.0f);

    /* 0x1809: raw CAN passthrough, bus 2 maps to CAN1, id 0x202. */
    payload[0] = 0x02u;
    payload[1] = 0x02u;
    payload[12] = 8u;
    payload[13] = 2u;
    for (unsigned i = 0u; i < 8u; ++i) {
        payload[4u + i] = (uint8_t)(0xA0u + i);
    }
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_CAN_RAW, payload, 14u) == RM_OK);
    CHECK(g_mock.can_calls == 1);
    CHECK(g_mock.can_bus[0] == PM_CAN_BUS_1);
    CHECK(g_mock.can_id[0] == 0x0202u);
    CHECK(g_mock.can_len[0] == 8u);
    CHECK(g_mock.can_data[0][0] == 0xA0u);

    /* 0x1801 with id 0x202 injects the cached feedback into the A5 frame. */
    pm_can_motor_set_feedback(&can, feedback);
    payload[0] = 0x02u;
    payload[1] = 0x02u;
    for (unsigned i = 0u; i < PM_CAN_FEEDBACK_LEN; ++i) {
        payload[2u + i] = 0xFFu;
    }
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_CAN_FORWARD, payload, 12u) == RM_OK);
    CHECK(g_mock.ext_calls == 1);
    CHECK(g_mock.ext_data[0][0] == 0xA5u);
    CHECK(g_mock.ext_data[0][7] == 1u);
    CHECK(g_mock.ext_data[0][8] == 2u);
    CHECK(g_mock.ext_data[0][16] == 10u);

    /* 0x1804 threshold update persists the 0x25-byte power_auto block. */
    for (unsigned i = 0u; i < 6u; ++i) {
        rm_put_le_f32(&payload[i * 4u], (i & 1u) ? 55.0f : 75.0f);
    }
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_THRESHOLD, payload, 0x18u) == RM_OK);
    CHECK(rm_get_le_f32(&params.power_auto.raw[0x09]) > 74.9f);
    CHECK(prot.ch[0].high_threshold == 75);
    CHECK(prot.ch[0].low_threshold == 55);
}

static void test_threshold_transaction(void)
{
    pm_output_t out;
    pm_power_sample_t ps;
    pm_protection_t prot;
    pm_can_motor_t can;
    pm_params_t params;
    pm_cmd_ctx_t ctx;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t payload[0x18];
    unsigned i;

    mock_reset_all();
    CHECK(pm_output_init(&out, &hal) == RM_OK);
    pm_power_sample_init(&ps, &hal, &out);
    pm_protection_init(&prot, &hal, &out);
    pm_can_motor_init(&can, &hal);
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    pm_power_auto_defaults(&params.power_auto, 0x0F000801u, 0x1234u);
    pm_commands_init(&ctx, &hal, &ps, &prot, &out, &can, &params, NULL, NULL);

    /* Last pair invalid: earlier valid pairs must not be applied either. */
    for (i = 0u; i < 6u; ++i) {
        rm_put_le_f32(&payload[i * 4u], 0.0f);
    }
    rm_put_le_f32(&payload[0], 75.0f);
    rm_put_le_f32(&payload[4], 55.0f);
    rm_put_le_f32(&payload[8], 76.0f);
    rm_put_le_f32(&payload[12], 56.0f);
    rm_put_le_f32(&payload[16], 65.0f); /* high < following low */
    rm_put_le_f32(&payload[20], 66.0f);
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_THRESHOLD, payload, 0x18u) ==
              RM_ERR_PARAM);
    CHECK(prot.ch[0].high_threshold == 80);
    CHECK(prot.ch[1].high_threshold == 80);
    CHECK(prot.ch[2].high_threshold == 80);

    /* Storage failure: live thresholds and RAM params roll back together. */
    rm_put_le_f32(&payload[0], 75.0f);
    rm_put_le_f32(&payload[4], 55.0f);
    rm_put_le_f32(&payload[8], 76.0f);
    rm_put_le_f32(&payload[12], 56.0f);
    rm_put_le_f32(&payload[16], 77.0f);
    rm_put_le_f32(&payload[20], 57.0f);
    g_mock.fail_env_set = true;
    g_mock.env_short_prot = &prot;
    CHECK(pm_commands_dispatch(&ctx, PM_CMD_THRESHOLD, payload, 0x18u) ==
              RM_ERR_IO);
    g_mock.fail_env_set = false;
    g_mock.env_short_prot = NULL;
    CHECK(pm_protection_is_shorted(&prot, 0u));
    CHECK(pm_protection_is_latched(&prot, 0u));
    CHECK(pm_protection_short_count(&prot, 0u) == 1u);
    CHECK(prot.ch[0].high_threshold == 80);
    CHECK(prot.ch[1].high_threshold == 80);
    CHECK(prot.ch[2].high_threshold == 80);
    CHECK_NEAR(pm_power_auto_param(&params.power_auto, 0u), 80.0f, 0.001f);
    CHECK_NEAR(pm_power_auto_param(&params.power_auto, 4u), 80.0f, 0.001f);
}

static void test_can_routing(void)
{
    pm_can_motor_t can;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t data[20];
    unsigned i;

    mock_reset_all();
    pm_can_motor_init(&can, &hal);
    for (i = 0u; i < sizeof(data); ++i) {
        data[i] = (uint8_t)i;
    }
    CHECK(sizeof(pm_can_slot_t) == 20u);
    CHECK(PM_CAN_QUEUE_DEPTH == 0x80u);
    CHECK(pm_can_motor_send(&can, PM_CAN_BUS_1, 0x201u, data, sizeof(data)) == RM_OK);
    CHECK(g_mock.can_calls == 3);
    CHECK(g_mock.can_bus[0] == PM_CAN_BUS_1);
    CHECK(g_mock.can_id[0] == 0x201u);
    CHECK(g_mock.can_len[0] == 8u);
    CHECK(g_mock.can_len[1] == 8u);
    CHECK(g_mock.can_len[2] == 4u);
    CHECK(g_mock.can_data[2][0] == 16u);
    CHECK(pm_can_motor_queue_count(&can, PM_CAN_BUS_1) == 0u);

    /* IDE, and the CAN2 ingress, select the 0x1807 event path. */
    CHECK(pm_can_motor_rx(&can, PM_CAN_BUS_1, 0x100u, false, data, 4u) == RM_OK);
    CHECK(pm_can_motor_rx(&can, PM_CAN_BUS_2, 0x180u, false, data, 4u) == RM_OK);
    CHECK(pm_can_motor_rx(&can, PM_CAN_BUS_1, 0x090C0000u, true, data, 4u) == RM_OK);
    CHECK(can.event_count == 0u);
    CHECK(!pm_can_motor_feedback_valid(&can));
    CHECK(pm_can_motor_rx(&can, PM_CAN_BUS_2, 0x090C0000u, true, data, 4u) == RM_OK);
    CHECK(can.event_count == 1u);
    CHECK(can.events[0].id == 0x090C0000u && can.events[0].len == 4u);
    CHECK(g_mock.can_calls == 3);
}

static void test_a5_roundtrip(void)
{
    uint8_t payload[10] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u};
    uint8_t frame[PM_A5_MAX_FRAME];
    pm_a5_parser_t parser;
    pm_a5_frame_t parsed;
    size_t total;
    size_t i;
    int result = PM_A5_NEED_MORE;

    total = pm_a5_encode(frame, sizeof(frame), 0x0202u, payload, sizeof(payload),
                         7u);
    CHECK(total == sizeof(payload) + 9u);
    CHECK(frame[0] == 0xA5u);
    pm_a5_parser_init(&parser);
    for (i = 0u; i < total; ++i) {
        result = pm_a5_parse_byte(&parser, frame[i], &parsed);
        if (result == PM_A5_COMPLETE) {
            break;
        }
    }
    CHECK(result == PM_A5_COMPLETE);
    CHECK(parsed.id == 0x0202u);
    CHECK(parsed.len == sizeof(payload));
    CHECK(memcmp(parsed.payload, payload, sizeof(payload)) == 0);

    frame[total - 1u] ^= 0xFFu;
    pm_a5_parser_init(&parser);
    for (i = 0u; (i < total) && (result != PM_A5_PARSE_ERROR); ++i) {
        result = pm_a5_parse_byte(&parser, frame[i], &parsed);
    }
    CHECK(result == PM_A5_PARSE_ERROR);
}

static void test_autotest_and_params_blobs(void)
{
    pm_autotest_t at;
    pm_params_t params;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t info[PM_CHEAKIN_INFO_SIZE];
    uint8_t ez[4] = {9u, 8u, 7u, 6u};
    size_t len = 0u;
    unsigned i;

    mock_reset_all();
    pm_autotest_init(&at, &hal);
    CHECK(pm_autotest_loopback(&at, PM_UART_RESERVE, 10u) == RM_OK);
    CHECK(at.loopback_ok);
    CHECK(pm_autotest_loopback(&at, PM_UART_A5, 1) != RM_OK);
    CHECK(pm_autotest_loopback(&at, PM_UART_A5, 2) != RM_OK);
    CHECK(pm_autotest_comm_start(&at, 10u, 0x28u, 3u) == RM_OK);
    CHECK(pm_autotest_comm_start(&at, 0u, 1u, 1u) == RM_ERR_PARAM);
    CHECK(pm_autotest_comm_step(&at, true) == RM_OK);
    CHECK(pm_autotest_comm_step(&at, false) == RM_ERR_IO);
    CHECK(at.comm_failures == 1u);

    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    for (i = 0u; i < PM_CHEAKIN_INFO_SIZE; ++i) {
        info[i] = (uint8_t)(0x30u + i);
    }
    CHECK(pm_params_set_cheakin_info(&params, info) == RM_OK);
    CHECK(pm_params_get_cheakin_info(&params, info) == RM_OK);
    CHECK(info[0] == 0x30u);
    CHECK(pm_params_set_factory_fg(&params, 0x5AA5C33Cu) == RM_OK);
    {
        uint32_t value = 0u;
        CHECK(pm_params_get_factory_fg(&params, &value) == RM_OK);
        CHECK(value == 0x5AA5C33Cu);
    }
    CHECK(pm_params_set_ezflash(&params, ez, sizeof(ez)) == RM_OK);
    for (i = 0u; i < sizeof(ez); ++i) {
        ez[i] = 0u;
    }
    CHECK(pm_params_get_ezflash(&params, ez, sizeof(ez), &len) == RM_OK);
    CHECK(len == 4u);
    CHECK(ez[0] == 9u);
}

static void test_shell_password_and_bounds(void)
{
    static const char salt[] =
        "p2kzlxm29dj2nxJhs*21?.,2ySG21opsdsd;ds][weQewIU";
    pm_output_t out;
    pm_power_sample_t ps;
    pm_protection_t prot;
    pm_can_motor_t can;
    pm_params_t params;
    pm_autotest_t at;
    pm_cmd_ctx_t ctx;
    pm_shell_t shell;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    uint8_t input[0x3Fu];
    uint8_t digest[RM_SHA256_DIGEST_LEN];
    char expected[PM_SHELL_PASSWORD_HEX + 1u];
    char line[32];
    size_t i;
    uint8_t overlong[PM_SHELL_LINE_MAX + 4u];

    mock_reset_all();
    pm_output_init(&out, &hal);
    pm_power_sample_init(&ps, &hal, &out);
    pm_protection_init(&prot, &hal, &out);
    pm_can_motor_init(&can, &hal);
    pm_params_init(&params, &hal, 0x0F000801u, 0x1234u);
    pm_autotest_init(&at, &hal);
    pm_commands_init(&ctx, &hal, &ps, &prot, &out, &can, &params, &shell, &at);
    pm_shell_init(&shell, &hal, &ctx);

    CHECK(pm_shell_generate_password(&shell) == RM_OK);
    CHECK(shell.password_valid);
    (void)memcpy(input, salt, sizeof(salt) - 1u);
    for (i = 0u; i < 16u; ++i) {
        input[(sizeof(salt) - 1u) + i] = (uint8_t)(0x40u + i);
    }
    rm_sha256(input, sizeof(input), digest);
    for (i = 0u; i < sizeof(digest); ++i) {
        static const char k_hex[] = "0123456789abcdef";
        expected[i * 2u] = k_hex[digest[i] >> 4];
        expected[(i * 2u) + 1u] = k_hex[digest[i] & 0x0Fu];
    }
    expected[PM_SHELL_PASSWORD_HEX] = '\0';
    CHECK(strcmp(shell.password_hex, expected) == 0);
    CHECK(pm_shell_is_protected(&shell));
    CHECK(pm_shell_auth(&shell, expected) == RM_OK);
    CHECK(!pm_shell_is_protected(&shell));
    CHECK(pm_shell_auth(&shell,
                        "00000000000000000000000000000000"
                        "00000000000000000000000000000000") == RM_ERR_CRC);

    /* INT32_MIN is a legal 32-bit argument; one past either end is not. */
    CHECK(pm_shell_execute(&shell, "power_calib_sample 0 -2147483648") ==
          RM_OK);
    CHECK(pm_shell_execute(&shell, "power_calib_sample 0 -0x80000000") ==
          RM_OK);
    CHECK(pm_shell_execute(&shell, "power_calib_sample 0 -2147483649") ==
          RM_ERR_PARAM);
    CHECK(pm_shell_execute(&shell, "power_calib_sample 0 2147483648") ==
          RM_ERR_PARAM);

    CHECK(pm_shell_execute(&shell, "Power_Ctrl 1 2") == RM_OK);
    CHECK(out.state[1] == 1u);

    /* The channel-4 maintenance path also honors the comm-loss shutdown. */
    prot.comm_lost = true;
    CHECK(pm_shell_execute(&shell, "Power_Ctrl 4 2") == RM_ERR_STATE);
    prot.comm_lost = false;

    (void)memset(overlong, 'A', sizeof(overlong));
    overlong[sizeof(overlong) - 1u] = (uint8_t)'\n';
    CHECK(pm_shell_feed(&shell, overlong, sizeof(overlong)) == RM_ERR_OVERFLOW);
    CHECK(pm_shell_execute(&shell, "a") == RM_ERR_NOT_FOUND);
    (void)snprintf(line, sizeof(line), "set budget 0 70");
    CHECK(pm_shell_execute(&shell, line) == RM_OK);
    CHECK_NEAR(prot.ch[0].budget, 70.0f, 0.01f);
}

/* Every command's accepted window is pinned so relaxing one entry fails. */
static void test_command_length_table(void)
{
    static const struct {
        uint16_t cmd;
        uint16_t min_len;
        uint16_t max_len;
    } expected[] = {
        {0x0004u, 2u, 2u},      {0x002Fu, 0u, 0u},
        {0x0031u, 21u, 0x200u}, {0x0032u, 0u, 0u},
        {0x0080u, 0u, 0u},      {0x0085u, 0u, 0u},
        {0x0100u, 0u, 0x200u},  {0x0103u, 1u, 0x200u},
        {0x0301u, 1u, 0x200u},  {0x0305u, 10u, 14u},
        {0x1200u, 13u, 13u},    {0x1204u, 4u, 4u},
        {0x1500u, 0u, 1u},      {0x1700u, 20u, 20u},
        {0x1801u, 2u, 0x78u},   {0x1802u, 3u, 3u},
        {0x1804u, 0x18u, 0x18u}, {0x1806u, 1u, 1u},
        {0x1808u, 5u, 5u},      {0x1809u, 14u, 14u},
        {0x1811u, 0u, 0u},      {0x1812u, 0x20u, 0x200u},
        {0x1813u, 0u, 0u},      {0x00E1u, 0u, 0x200u},
        {0x00E3u, 0u, 0x200u},  {0x00E5u, 0u, 0x200u},
        {0x00E7u, 0u, 0x200u},  {0x00E9u, 0u, 0x200u},
        {0x00EBu, 0u, 0x200u},  {0x00EDu, 0u, 0x200u},
        {0x00EFu, 0u, 0x200u}
    };
    size_t count = 0u;
    const pm_cmd_entry_t *table = pm_commands_table(&count);
    size_t i;
    int found = 0;

    CHECK(count == RM_ARRAY_SIZE(expected));
    for (i = 0u; i < RM_ARRAY_SIZE(expected); ++i) {
        size_t j;

        found = 0;
        for (j = 0u; j < count; ++j) {
            if ((table[j].cmd == expected[i].cmd) &&
                (table[j].min_len == expected[i].min_len) &&
                (table[j].max_len == expected[i].max_len)) {
                found = 1;
                break;
            }
        }
        CHECK(found);
    }
}

typedef struct debug_capture {
    unsigned count;
    uint16_t cmd[8];
    uint8_t data[8][8];
    size_t len[8];
} debug_capture_t;

static rm_err_t capture_debug(void *user, uint16_t cmd, const uint8_t *data,
                              size_t len)
{
    debug_capture_t *cap = (debug_capture_t *)user;
    unsigned i = cap->count;

    if (i < 8u) {
        cap->cmd[i] = cmd;
        cap->len[i] = len;
        if ((data != NULL) && (len <= sizeof(cap->data[0]))) {
            (void)memcpy(cap->data[i], data, len);
        }
    }
    cap->count++;
    return RM_OK;
}

static rm_err_t busy_debug(void *user, uint16_t cmd, const uint8_t *data,
                           size_t len)
{
    (void)user;
    (void)cmd;
    (void)data;
    (void)len;
    return RM_ERR_BUSY;
}

/* 0xE1..0xEF records must be copied into a FIFO and delivered one by one. */
static void test_debug_queue_delivery(void)
{
    pm_cmd_ctx_t ctx;
    pm_hal_t hal = {&g_mock_ops, &g_mock};
    debug_capture_t cap;
    uint8_t a[3] = {0x11u, 0x22u, 0x33u};
    uint8_t b[2] = {0x44u, 0x55u};
    uint8_t filler = 0x5Au;
    unsigned i;

    mock_reset_all();
    (void)memset(&cap, 0, sizeof(cap));
    pm_commands_init(&ctx, &hal, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    pm_commands_set_debug_consumer(&ctx, capture_debug, &cap);

    CHECK(pm_commands_dispatch(&ctx, 0x00E1u, a, sizeof(a)) == RM_OK);
    CHECK(pm_commands_dispatch(&ctx, 0x00E3u, b, sizeof(b)) == RM_OK);
    CHECK(ctx.state.debug_queued == 2u);
    CHECK(pm_commands_debug_drain(&ctx) == 2u);
    CHECK(cap.count == 2u);
    CHECK(cap.cmd[0] == 0x00E1u && cap.len[0] == sizeof(a) &&
          memcmp(cap.data[0], a, sizeof(a)) == 0);
    CHECK(cap.cmd[1] == 0x00E3u && cap.len[1] == sizeof(b) &&
          memcmp(cap.data[1], b, sizeof(b)) == 0);
    CHECK(ctx.state.debug_queued == 0u);

    /* A busy consumer keeps the record at the head for a later retry. */
    CHECK(pm_commands_dispatch(&ctx, 0x00E5u, a, sizeof(a)) == RM_OK);
    pm_commands_set_debug_consumer(&ctx, busy_debug, NULL);
    CHECK(pm_commands_debug_drain(&ctx) == 0u);
    CHECK(ctx.state.debug_queued == 1u);
    pm_commands_set_debug_consumer(&ctx, capture_debug, &cap);
    CHECK(pm_commands_debug_drain(&ctx) == 1u);
    CHECK(cap.count == 3u && cap.cmd[2] == 0x00E5u &&
          cap.len[2] == sizeof(a) && memcmp(cap.data[2], a, sizeof(a)) == 0);

    /* The FIFO holds four records; the fifth is rejected but counted. */
    for (i = 0u; i < PM_CMD_DEBUG_QUEUE_DEPTH; ++i) {
        CHECK(pm_commands_dispatch(&ctx, 0x00E5u, &filler, 1u) == RM_OK);
    }
    CHECK(pm_commands_dispatch(&ctx, 0x00E7u, &filler, 1u) == RM_ERR_BUSY);
    CHECK(ctx.state.debug_dropped == 1u);
    CHECK(pm_commands_debug_drain(&ctx) == PM_CMD_DEBUG_QUEUE_DEPTH);
}

int main(void)
{
    test_power_conversion_and_average();
    test_power_overcurrent_and_calibration();
    test_repeated_on_keeps_integral();
    test_protection_integration_latch_and_watchdog();
    test_protection_short_priority();
    test_params_power_auto_layout();
    test_command_length_rejection();
    test_command_behaviour();
    test_threshold_transaction();
    test_can_routing();
    test_a5_roundtrip();
    test_autotest_and_params_blobs();
    test_shell_password_and_bounds();
    test_command_length_table();
    test_debug_queue_delivery();

    (void)printf("PM tests: %d checks, %d failures\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}
