#ifndef PM_SHELL_H
#define PM_SHELL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_SHELL_LINE_MAX 128u
#define PM_SHELL_MAX_ARGS 6u
#define PM_SHELL_PASSWORD_HEX 64u
/* Password-prompt scratch buffer (0x3F) and the DEL (0x7F) edit key. */
#define PM_SHELL_INPUT_BUF 0x3Fu
#define PM_SHELL_KEY_DEL 0x7Fu

struct pm_cmd_ctx;

/* Debug function IDs mirroring the reference shell function list. */
typedef enum {
    PM_DBG_REBOOT = 1,
    PM_DBG_EPPROM_WRITE = 2,
    PM_DBG_PROTECT_ENABLE = 3,
    PM_DBG_PROTECT_DISABLE = 4,
    PM_DBG_EPPROM_PRINTF = 5,
    PM_DBG_SAVE_SYS_PARAM = 6,
    PM_DBG_PS = 7,
    PM_DBG_STANDBY = 8,
    PM_DBG_POWER_CTRL = 9,
    PM_DBG_POWER_MEASURE = 10,
    PM_DBG_CAN1_SEND = 11,
    PM_DBG_CAN2_SEND = 12,
    PM_DBG_RESERVE_SERIAL_SEND = 13,
    PM_DBG_MAIN_SERIAL_SEND = 14,
    PM_DBG_STUDENT_SERIAL_SEND = 15,
    PM_DBG_CHIP_TEMP = 16,
    PM_DBG_COMM_TEST_START = 17,
    PM_DBG_CALIB_SAMPLE = 18,
    PM_DBG_CALIB_CAL = 19,
    PM_DBG_PROTECT_TRIGGER = 20
} pm_debug_fid_t;

typedef struct pm_shell {
    const pm_hal_t *hal;
    struct pm_cmd_ctx *ctx;
    uint8_t line[PM_SHELL_LINE_MAX];
    size_t line_len;
    bool overflow;
    bool protect_enabled;
    bool password_valid;
    char password_hex[PM_SHELL_PASSWORD_HEX + 1u];
    uint8_t mode; /* 0 = dec, 1 = hex */
} pm_shell_t;

void pm_shell_init(pm_shell_t *shell, const pm_hal_t *hal, struct pm_cmd_ctx *ctx);
rm_err_t pm_shell_feed(pm_shell_t *shell, const uint8_t *data, size_t len);
rm_err_t pm_shell_execute(pm_shell_t *shell, const char *line);
rm_err_t pm_shell_generate_password(pm_shell_t *shell);
rm_err_t pm_shell_auth(pm_shell_t *shell, const char *candidate);
bool pm_shell_is_protected(const pm_shell_t *shell);
rm_err_t pm_shell_set_protect(pm_shell_t *shell, bool enable);
size_t pm_shell_password_ascii(const pm_shell_t *shell, char out[PM_SHELL_PASSWORD_HEX + 1u]);
rm_err_t pm_shell_debug_exec(pm_shell_t *shell, uint16_t fid, const int32_t *args,
                             size_t argc);

#ifdef __cplusplus
}
#endif

#endif /* PM_SHELL_H */
