#ifndef PM_COMMANDS_H
#define PM_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_a5.h"
#include "pm/pm_can_motor.h"
#include "pm/pm_hal.h"
#include "pm/pm_output.h"
#include "pm/pm_params.h"
#include "pm/pm_power_sample.h"
#include "pm/pm_protection.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Registered command IDs (31 entries, including the 0xE1..0xEF debug range). */
#define PM_CMD_SET_ADDRESS 0x0004u
#define PM_CMD_REPORT_2F 0x002Fu
#define PM_CMD_FACTORY_FG 0x0031u
#define PM_CMD_CHEAKIN_READ 0x0032u
#define PM_CMD_DEVICE_INFO 0x0080u
#define PM_CMD_RESET 0x0085u
#define PM_CMD_LOOPBACK 0x0100u
#define PM_CMD_FORWARD_103 0x0103u
#define PM_CMD_FORWARD_301 0x0301u
#define PM_CMD_FORWARD_305 0x0305u
#define PM_CMD_PARAM_1200 0x1200u
#define PM_CMD_PARAM_1204 0x1204u
#define PM_CMD_ADDR_1500 0x1500u
#define PM_CMD_MOTOR_FORWARD 0x1700u
#define PM_CMD_STUDENT_UPLINK 0x1800u
#define PM_CMD_CAN_FORWARD 0x1801u
#define PM_CMD_POWER_CTRL 0x1802u
#define PM_CMD_POWER_STATUS 0x1803u
#define PM_CMD_THRESHOLD 0x1804u
#define PM_CMD_POWER_VALUES 0x1805u
#define PM_CMD_BUDGET_RELOAD 0x1806u
#define PM_CMD_EXT_CAN_FORWARD 0x1807u
#define PM_CMD_THRESHOLD_ONE 0x1808u
#define PM_CMD_CAN_RAW 0x1809u
#define PM_CMD_CALIB_DUMP 0x1811u
#define PM_CMD_CALIB_APPLY 0x1812u
#define PM_CMD_LOOPBACK_TEST 0x1813u
#define PM_CMD_DEBUG_FIRST 0x00E1u
#define PM_CMD_DEBUG_LAST 0x00EFu
/* Per-id debug commands of the 0xE1..0xEF test range. */
#define PM_CMD_DEBUG_1 0x00E1u
#define PM_CMD_DEBUG_2 0x00E3u
#define PM_CMD_DEBUG_3 0x00E5u
#define PM_CMD_DEBUG_4 0x00E7u
#define PM_CMD_DEBUG_5 0x00E9u
#define PM_CMD_DEBUG_6 0x00EBu
#define PM_CMD_DEBUG_7 0x00EDu
#define PM_CMD_DEBUG_8 0x00EFu
/* Reply id carried when answering CHEAKIN_READ (0x32). */
#define PM_CMD_CHEAKIN_REPLY 0x0033u

#define PM_CMD_CHEAKIN_MAGIC 0x5DFF09E4u
#define PM_CMD_FORWARD_103_MS 100u
#define PM_CMD_FORWARD_301_MS 1000u
#define PM_CMD_FORWARD_305_MS 0x5Eu
#define PM_CMD_FORWARD_301_BUDGET_DEFAULT 0xE88u
#define PM_CMD_FORWARD_301_BUDGET_MODE7 0x1400u
#define PM_CMD_CALIB_DUMP_LEN 0x68u
#define PM_CMD_DEBUG_BUF_LEN 128u
#define PM_CMD_DEBUG_QUEUE_DEPTH 4u
#define PM_CMD_EXT_CAN_LEN 17u

typedef struct pm_cmd_debug_record {
    uint16_t cmd;
    uint16_t len;
    uint8_t data[PM_CMD_DEBUG_BUF_LEN];
} pm_cmd_debug_record_t;

typedef struct pm_cmd_state {
    uint32_t start_count;
    uint32_t run_time_ms;
    uint32_t start_ms;
    uint8_t robot_type;
    uint8_t robot_id;
    uint8_t param1200[13];
    uint32_t param1204;
    uint8_t motor_forward[20];
    uint8_t debug_buf[PM_CMD_DEBUG_BUF_LEN];
    size_t debug_len;
    uint16_t debug_cmd;
    uint32_t debug_count;
    pm_cmd_debug_record_t debug_q[PM_CMD_DEBUG_QUEUE_DEPTH];
    uint8_t debug_head;
    uint8_t debug_queued;
    uint32_t debug_dropped;
    uint32_t last_103_ms;
    uint32_t last_301_ms;
    uint32_t last_305_ms;
    uint32_t budget_301;
    rm_addr_t receiver;
    uint8_t status_pending;
    uint32_t status_seq;
    bool calib_token_valid;
    uint32_t calib_token;
    uint8_t extcan[PM_CMD_EXT_CAN_LEN];
    uint8_t a5_seq;
} pm_cmd_state_t;

struct pm_shell;
struct pm_autotest;

typedef struct pm_cmd_ctx {
    const pm_hal_t *hal;
    pm_power_sample_t *power;
    pm_protection_t *prot;
    pm_output_t *out;
    pm_can_motor_t *can;
    pm_params_t *params;
    struct pm_shell *shell;
    struct pm_autotest *autotest;
    pm_cmd_state_t state;
    void (*rx_notify)(void *user);
    void *rx_user;
    /* 0xE1..0xEF debug records are copied into a small FIFO and delivered
     * one at a time by pm_commands_debug_drain(). */
    rm_err_t (*debug_consumer)(void *user, uint16_t cmd, const uint8_t *data,
                               size_t len);
    void *debug_user;
} pm_cmd_ctx_t;

typedef rm_err_t (*pm_cmd_handler_fn)(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                      size_t len);

/* Returns non-OK to keep the current debug record queued for a later drain. */
typedef rm_err_t (*pm_cmd_debug_consumer_fn)(void *user, uint16_t cmd,
                                             const uint8_t *data, size_t len);

typedef struct pm_cmd_entry {
    uint16_t cmd;
    uint16_t min_len;
    uint16_t max_len;
    pm_cmd_handler_fn handler;
    uint8_t a5_only; /* registered only on the 0xA5 extension transport */
} pm_cmd_entry_t;

void pm_commands_init(pm_cmd_ctx_t *ctx, const pm_hal_t *hal,
                      pm_power_sample_t *power, pm_protection_t *prot,
                      pm_output_t *out, pm_can_motor_t *can, pm_params_t *params,
                      struct pm_shell *shell, struct pm_autotest *autotest);

const pm_cmd_entry_t *pm_commands_table(size_t *count);
rm_err_t pm_commands_dispatch(pm_cmd_ctx_t *ctx, uint16_t cmd,
                              const uint8_t *payload, size_t len);

void pm_commands_set_debug_consumer(pm_cmd_ctx_t *ctx,
                                    pm_cmd_debug_consumer_fn consumer,
                                    void *user);
/* Delivers every queued debug record to the consumer; returns the count. */
size_t pm_commands_debug_drain(pm_cmd_ctx_t *ctx);
rm_err_t pm_commands_dispatch_frame(pm_cmd_ctx_t *ctx, rm_addr_t sender,
                                    uint16_t cmd,
                                    const uint8_t *payload, size_t len);
uint8_t pm_commands_error_code(rm_err_t err);

/* Mark a new 0x1803 state; a concurrent send must not clear it. */
void pm_commands_request_status(pm_cmd_ctx_t *ctx);
rm_err_t pm_commands_send_1803(pm_cmd_ctx_t *ctx);
rm_err_t pm_commands_send_1805(pm_cmd_ctx_t *ctx);
rm_err_t pm_commands_send_1807(pm_cmd_ctx_t *ctx, const uint8_t *data, size_t len);
rm_err_t pm_commands_send_1800(pm_cmd_ctx_t *ctx, const uint8_t *payload, size_t len);
rm_err_t pm_commands_a5_dispatch(pm_cmd_ctx_t *ctx, const pm_a5_frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* PM_COMMANDS_H */
