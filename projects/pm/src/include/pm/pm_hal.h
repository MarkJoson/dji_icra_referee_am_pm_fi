#ifndef PM_HAL_H
#define PM_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/proto/frame.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_MC_ADDR ((rm_addr_t){1u, 0u})

/* Port / bus identifiers used by the PM board. */
#define PM_UART_PROTOCOL 5u
#define PM_UART_SHELL 1u
#define PM_UART_A5 6u
#define PM_UART_RESERVE PM_UART_PROTOCOL /* legacy name for physical UART5 */

#define PM_CAN_BUS_1 1u
#define PM_CAN_BUS_2 2u

#define PM_GPIO_PORT_B 1u
#define PM_GPIO_PORT_C 2u
#define PM_GPIO_PORT_D 3u

#define PM_GPIO_PIN_B0 0u
#define PM_GPIO_PIN_B1 1u
#define PM_GPIO_PIN_B2 2u
#define PM_GPIO_PIN_B10 10u
#define PM_GPIO_PIN_D11 11u
#define PM_GPIO_PIN_D12 12u

/* EXTI lines used by the three short-circuit inputs. */
#define PM_EXTI_SHOOTER 0x1000u
#define PM_EXTI_GIMBAL 0x4000u
#define PM_EXTI_CHASSIS 0x2000u

#define PM_HAL_LOG_MAX 64u

typedef void (*pm_adc_frame_cb_t)(void *user, const uint16_t *samples, size_t count);

typedef struct pm_hal_ops {
    rm_err_t (*adc_scan_start)(pm_adc_frame_cb_t cb, void *cb_user, void *hal_user);
    void (*adc_scan_stop)(void *hal_user);

    rm_err_t (*gpio_write)(uint8_t port, uint8_t pin, bool level, void *hal_user);
    rm_err_t (*gpio_read)(uint8_t port, uint8_t pin, bool *level, void *hal_user);
    rm_err_t (*gpio_toggle)(uint8_t port, uint8_t pin, void *hal_user);

    bool (*exti_pending)(uint16_t mask, void *hal_user);
    rm_err_t (*exti_clear)(uint16_t mask, void *hal_user);
    rm_err_t (*exti_trigger)(uint16_t mask, void *hal_user);
    /* Re-arm a line after a short latch was cleared and the output is turned
     * back on.  Optional; NULL means the platform leaves it enabled. */
    rm_err_t (*exti_enable)(uint16_t mask, void *hal_user);

    rm_err_t (*can_send)(uint8_t bus, uint32_t id, const uint8_t *data,
                         uint8_t len, void *hal_user);
    rm_err_t (*can_ext_send)(const uint8_t *data, size_t len, void *hal_user);

    /* Frame transport abstraction: the common protocol layer performs A/B
     * framing, CRC and XTEA; the PM module only supplies receiver/cmd/payload. */
    rm_err_t (*frame_send)(rm_addr_t receiver, uint16_t cmd, const uint8_t *payload,
                           size_t len, void *hal_user);
    rm_err_t (*uart_send)(uint8_t port, const uint8_t *data, size_t len,
                          void *hal_user);

    rm_err_t (*env_get)(const char *key, void *buf, size_t cap, size_t *out_len,
                        void *hal_user);
    rm_err_t (*env_set)(const char *key, const void *buf, size_t len, void *hal_user);
    rm_err_t (*env_erase)(const char *key, void *hal_user);

    rm_err_t (*uid_read)(uint8_t out[12], void *hal_user);
    rm_err_t (*rng)(uint8_t *buf, size_t len, void *hal_user);

    uint32_t (*now_ms)(void *hal_user);
    void (*delay_ms)(uint32_t ms, void *hal_user);

    rm_err_t (*log)(const char *msg, void *hal_user);

    rm_err_t (*system_reset)(void *hal_user);

    /* Optional critical-section hooks for the ON/fault transaction. */
    uint32_t (*irq_save)(void *hal_user);
    void (*irq_restore)(void *hal_user, uint32_t state);

    /* Half-duplex test transport used by AUTOTEST loopback. */
    rm_err_t (*test_exchange)(const uint8_t *tx, size_t tx_len, uint8_t *rx,
                              size_t rx_cap, size_t *rx_len, uint32_t timeout_ms,
                              void *hal_user);
} pm_hal_ops_t;

typedef struct pm_hal {
    const pm_hal_ops_t *ops;
    void *user;
} pm_hal_t;

rm_err_t pm_hal_gpio_write(const pm_hal_t *hal, uint8_t port, uint8_t pin, bool level);
rm_err_t pm_hal_gpio_read(const pm_hal_t *hal, uint8_t port, uint8_t pin, bool *level);
rm_err_t pm_hal_gpio_toggle(const pm_hal_t *hal, uint8_t port, uint8_t pin);
bool pm_hal_exti_pending(const pm_hal_t *hal, uint16_t mask);
rm_err_t pm_hal_exti_clear(const pm_hal_t *hal, uint16_t mask);
rm_err_t pm_hal_exti_trigger(const pm_hal_t *hal, uint16_t mask);
rm_err_t pm_hal_exti_enable(const pm_hal_t *hal, uint16_t mask);
rm_err_t pm_hal_can_send(const pm_hal_t *hal, uint8_t bus, uint32_t id,
                         const uint8_t *data, uint8_t len);
rm_err_t pm_hal_can_ext_send(const pm_hal_t *hal, const uint8_t *data, size_t len);
rm_err_t pm_hal_frame_send(const pm_hal_t *hal, rm_addr_t receiver, uint16_t cmd,
                           const uint8_t *payload, size_t len);
rm_err_t pm_hal_uart_send(const pm_hal_t *hal, uint8_t port, const uint8_t *data,
                          size_t len);
rm_err_t pm_hal_env_get(const pm_hal_t *hal, const char *key, void *buf,
                        size_t cap, size_t *out_len);
rm_err_t pm_hal_env_set(const pm_hal_t *hal, const char *key, const void *buf,
                        size_t len);
rm_err_t pm_hal_env_erase(const pm_hal_t *hal, const char *key);
rm_err_t pm_hal_uid_read(const pm_hal_t *hal, uint8_t out[12]);
rm_err_t pm_hal_rng(const pm_hal_t *hal, uint8_t *buf, size_t len);
uint32_t pm_hal_now_ms(const pm_hal_t *hal);
void pm_hal_delay_ms(const pm_hal_t *hal, uint32_t ms);
rm_err_t pm_hal_log(const pm_hal_t *hal, const char *msg);
rm_err_t pm_hal_system_reset(const pm_hal_t *hal);
uint32_t pm_hal_irq_save(const pm_hal_t *hal);
void pm_hal_irq_restore(const pm_hal_t *hal, uint32_t state);
bool pm_hal_irq_available(const pm_hal_t *hal);
rm_err_t pm_hal_test_exchange(const pm_hal_t *hal, const uint8_t *tx, size_t tx_len,
                              uint8_t *rx, size_t rx_cap, size_t *rx_len,
                              uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* PM_HAL_H */
