#include "pm/pm_shell.h"

#include <stdio.h>
#include <string.h>

#include "pm/pm_autotest.h"
#include "pm/pm_commands.h"
#include "rm/crypto/sha256.h"

/* 47-byte password salt from the reference image (0x08026ff8). */
static const char k_pm_password_salt[] =
    "p2kzlxm29dj2nxJhs*21?.,2ySG21opsdsd;ds][weQewIU";
RM_STATIC_ASSERT(sizeof(k_pm_password_salt) - 1u == 0x2Fu,
                 "password salt must be 47 bytes");

typedef struct pm_shell_dbg_name {
    const char *name;
    uint16_t fid;
} pm_shell_dbg_name_t;

static const pm_shell_dbg_name_t k_debug_names[] = {
    {"reboot", PM_DBG_REBOOT},
    {"epprom_write", PM_DBG_EPPROM_WRITE},
    {"debug_cmd_protect_enable", PM_DBG_PROTECT_ENABLE},
    {"debug_cmd_protect_disable", PM_DBG_PROTECT_DISABLE},
    {"epprom_printf", PM_DBG_EPPROM_PRINTF},
    {"save_sys_param", PM_DBG_SAVE_SYS_PARAM},
    {"ps", PM_DBG_PS},
    {"mcu_enter_standby", PM_DBG_STANDBY},
    {"Power_Ctrl", PM_DBG_POWER_CTRL},
    {"Power_Measure_Display", PM_DBG_POWER_MEASURE},
    {"Can1_Send", PM_DBG_CAN1_SEND},
    {"Can2_Send", PM_DBG_CAN2_SEND},
    {"Reserve_Serial_Send", PM_DBG_RESERVE_SERIAL_SEND},
    {"MainCtrl_Serial_Send", PM_DBG_MAIN_SERIAL_SEND},
    {"Student_Serial_Send", PM_DBG_STUDENT_SERIAL_SEND},
    {"chip_temp_print_crtl", PM_DBG_CHIP_TEMP},
    {"communication_test_start", PM_DBG_COMM_TEST_START},
    {"power_calib_sample", PM_DBG_CALIB_SAMPLE},
    {"power_calib_cal", PM_DBG_CALIB_CAL},
    {"power_protect_trigger", PM_DBG_PROTECT_TRIGGER}
};

static void pm_shell_write(pm_shell_t *shell, const char *text)
{
    if ((shell == NULL) || (text == NULL)) {
        return;
    }
    (void)pm_hal_uart_send(shell->hal, PM_UART_SHELL, (const uint8_t *)text,
                           strlen(text));
}

void pm_shell_init(pm_shell_t *shell, const pm_hal_t *hal, struct pm_cmd_ctx *ctx)
{
    if (shell == NULL) {
        return;
    }
    (void)memset(shell, 0, sizeof(*shell));
    shell->hal = hal;
    shell->ctx = ctx;
    shell->mode = 0u;
}

static size_t pm_shell_tokenize(char *line, char *argv[], size_t max_args)
{
    size_t argc = 0u;
    char *p = line;

    while ((*p != '\0') && (argc < max_args)) {
        while (*p == ' ') {
            ++p;
        }
        if (*p == '\0') {
            break;
        }
        argv[argc] = p;
        argc++;
        while ((*p != '\0') && (*p != ' ')) {
            ++p;
        }
        if (*p == ' ') {
            *p = '\0';
            ++p;
        }
    }
    return argc;
}

static bool pm_shell_parse_i32(const char *text, int32_t *value)
{
    uint32_t parsed = 0u;
    uint32_t limit;
    bool negative = false;
    const char *p = text;

    if ((text == NULL) || (value == NULL) || (*p == '\0')) {
        return false;
    }
    if ((*p == '-') || (*p == '+')) {
        negative = (*p == '-');
        ++p;
    }
    limit = negative ? (uint32_t)INT32_MIN : (uint32_t)INT32_MAX;
    if ((p[0] == '0') && ((p[1] == 'x') || (p[1] == 'X'))) {
        p += 2;
        if (*p == '\0') {
            return false;
        }
        while (*p != '\0') {
            int digit;

            if ((*p >= '0') && (*p <= '9')) {
                digit = *p - '0';
            } else if ((*p >= 'a') && (*p <= 'f')) {
                digit = (*p - 'a') + 10;
            } else if ((*p >= 'A') && (*p <= 'F')) {
                digit = (*p - 'A') + 10;
            } else {
                return false;
            }
            if (parsed > ((limit - (uint32_t)digit) / 16u)) {
                return false;
            }
            parsed = (parsed * 16u) + (uint32_t)digit;
            ++p;
        }
    } else {
        if (*p == '\0') {
            return false;
        }
        while (*p != '\0') {
            int digit;

            if ((*p < '0') || (*p > '9')) {
                return false;
            }
            digit = *p - '0';
            if (parsed > ((limit - (uint32_t)digit) / 10u)) {
                return false;
            }
            parsed = (parsed * 10u) + (uint32_t)digit;
            ++p;
        }
    }
    if (negative) {
        *value = (parsed == 0x80000000u) ? INT32_MIN : -(int32_t)parsed;
    } else {
        *value = (int32_t)parsed;
    }
    return true;
}

static void pm_shell_help(pm_shell_t *shell)
{
    pm_shell_write(shell,
                   "help read set hex dec password protect\r\n"
                   "read v0..v2|i0..i2|p0..p2|status\r\n"
                   "set budget <ch> <value>\r\n"
                   "protect <32-hex-password>\r\n"
                   "debug: reboot Power_Ctrl power_calib_sample "
                   "power_calib_cal power_protect_trigger\r\n");
}

static rm_err_t pm_shell_read(pm_shell_t *shell, const char *name)
{
    char text[64];
    const float *values;
    int written;

    if ((shell == NULL) || (shell->ctx == NULL) || (name == NULL)) {
        return RM_ERR_STATE;
    }
    values = (shell->ctx->power == NULL)
                 ? NULL
                 : pm_power_sample_values(shell->ctx->power);
    if ((name[0] == 'v') && (name[1] >= '0') && (name[1] <= '2') &&
        (name[2] == '\0') && (values != NULL)) {
        unsigned ch = (unsigned)(name[1] - '0');
        written = snprintf(text, sizeof(text), "v%u=%f\r\n", ch,
                           (double)values[ch * 3u]);
    } else if ((name[0] == 'i') && (name[1] >= '0') && (name[1] <= '2') &&
               (name[2] == '\0') && (values != NULL)) {
        unsigned ch = (unsigned)(name[1] - '0');
        written = snprintf(text, sizeof(text), "i%u=%f\r\n", ch,
                           (double)values[(ch * 3u) + 1u]);
    } else if ((name[0] == 'p') && (name[1] >= '0') && (name[1] <= '2') &&
               (name[2] == '\0') && (shell->ctx->prot != NULL)) {
        unsigned ch = (unsigned)(name[1] - '0');
        written = snprintf(text, sizeof(text), "p%u=%f\r\n", ch,
                           (double)shell->ctx->prot->ch[ch].average_power);
    } else if (strcmp(name, "status") == 0) {
        written = snprintf(text, sizeof(text), "status=0x%X\r\n",
                           (unsigned)pm_output_status_mask(shell->ctx->out));
    } else {
        return RM_ERR_PARAM;
    }
    if (written < 0) {
        return RM_ERR_IO;
    }
    pm_shell_write(shell, text);
    return RM_OK;
}

static rm_err_t pm_shell_set(pm_shell_t *shell, char *argv[], size_t argc)
{
    int32_t ch;
    int32_t value;
    char text[48];
    int written;

    if ((shell->ctx == NULL) || (shell->ctx->prot == NULL)) {
        return RM_ERR_STATE;
    }
    if ((argc != 4u) || (strcmp(argv[1], "budget") != 0)) {
        return RM_ERR_PARAM;
    }
    if ((!pm_shell_parse_i32(argv[2], &ch)) ||
        (!pm_shell_parse_i32(argv[3], &value)) || (ch < 0) || (ch > 2)) {
        return RM_ERR_PARAM;
    }
    if (pm_protection_set_budget(shell->ctx->prot, (unsigned)ch,
                                 (float)value) != RM_OK) {
        return RM_ERR_PARAM;
    }
    written = snprintf(text, sizeof(text), "budget%u=%d\r\n", (unsigned)ch,
                       (int)value);
    if (written < 0) {
        return RM_ERR_IO;
    }
    pm_shell_write(shell, text);
    return RM_OK;
}

static void pm_shell_hex_encode(const uint8_t *data, size_t len, char *out)
{
    static const char k_hex[] = "0123456789abcdef";
    size_t i;

    for (i = 0u; i < len; ++i) {
        out[i * 2u] = k_hex[data[i] >> 4];
        out[(i * 2u) + 1u] = k_hex[data[i] & 0x0Fu];
    }
    out[len * 2u] = '\0';
}

rm_err_t pm_shell_generate_password(pm_shell_t *shell)
{
    uint8_t random_bytes[16];
    uint8_t input[PM_SHELL_INPUT_BUF];
    uint8_t digest[RM_SHA256_DIGEST_LEN];
    char text[96];
    uint8_t factory = 0u;
    int written;

    if (shell == NULL) {
        return RM_ERR_PARAM;
    }
    if (pm_hal_rng(shell->hal, random_bytes, sizeof(random_bytes)) != RM_OK) {
        return RM_ERR_HW;
    }
    (void)memcpy(input, k_pm_password_salt, sizeof(k_pm_password_salt) - 1u);
    (void)memcpy(&input[sizeof(k_pm_password_salt) - 1u], random_bytes,
                 sizeof(random_bytes));
    rm_sha256(input, sizeof(input), digest);
    pm_shell_hex_encode(digest, sizeof(digest), shell->password_hex);
    shell->password_valid = true;
    if ((shell->ctx != NULL) && (shell->ctx->params != NULL)) {
        factory = pm_power_auto_factory_fg(&shell->ctx->params->power_auto);
    }
    shell->protect_enabled = (factory == (uint8_t)PM_FACTORY_FG_CHAR);
    written = snprintf(text, sizeof(text), "password=%s\r\n", shell->password_hex);
    if (written < 0) {
        return RM_ERR_IO;
    }
    pm_shell_write(shell, text);
    return RM_OK;
}

rm_err_t pm_shell_auth(pm_shell_t *shell, const char *candidate)
{
    size_t i;
    uint8_t diff = 0u;

    if ((shell == NULL) || (candidate == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((!shell->password_valid) || (strlen(candidate) != PM_SHELL_PASSWORD_HEX)) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < PM_SHELL_PASSWORD_HEX; ++i) {
        diff |= (uint8_t)((uint8_t)candidate[i] ^ (uint8_t)shell->password_hex[i]);
    }
    if (diff != 0u) {
        pm_shell_write(shell, "password wrong!\r\n");
        return RM_ERR_CRC;
    }
    shell->protect_enabled = false;
    pm_shell_write(shell, "CMD protect disable\r\n");
    return RM_OK;
}

bool pm_shell_is_protected(const pm_shell_t *shell)
{
    return (shell != NULL) && shell->protect_enabled;
}

rm_err_t pm_shell_set_protect(pm_shell_t *shell, bool enable)
{
    if (shell == NULL) {
        return RM_ERR_PARAM;
    }
    shell->protect_enabled = enable;
    pm_shell_write(shell, enable ? "Debug common protect enable.\r\n"
                                 : "Debug common protect disable.\r\n");
    return RM_OK;
}

size_t pm_shell_password_ascii(const pm_shell_t *shell,
                               char out[PM_SHELL_PASSWORD_HEX + 1u])
{
    size_t len = 0u;

    if ((shell == NULL) || (out == NULL) || (!shell->password_valid)) {
        return 0u;
    }
    len = strlen(shell->password_hex);
    (void)memcpy(out, shell->password_hex, len + 1u);
    return len;
}

rm_err_t pm_shell_debug_exec(pm_shell_t *shell, uint16_t fid, const int32_t *args,
                             size_t argc)
{
    char text[64];
    int written;
    rm_err_t rc = RM_OK;

    if (shell == NULL) {
        return RM_ERR_PARAM;
    }
    switch (fid) {
    case PM_DBG_REBOOT:
        rc = pm_hal_system_reset(shell->hal);
        break;
    case PM_DBG_PROTECT_ENABLE:
        rc = pm_shell_set_protect(shell, true);
        break;
    case PM_DBG_PROTECT_DISABLE:
        rc = pm_shell_set_protect(shell, false);
        break;
    case PM_DBG_SAVE_SYS_PARAM:
        if ((shell->ctx == NULL) || (shell->ctx->params == NULL)) {
            rc = RM_ERR_STATE;
        } else {
            rc = pm_params_save_power_auto(shell->ctx->params);
        }
        break;
    case PM_DBG_POWER_CTRL:
        if ((argc < 2u) || (shell->ctx == NULL) || (shell->ctx->out == NULL) ||
            (args == NULL)) {
            rc = RM_ERR_PARAM;
        } else {
            if ((args[1] < 0) || (args[1] > 2)) {
                rc = RM_ERR_PARAM;
            } else if ((args[0] != PM_OUT_ALL) && (args[0] != PM_OUT_CHANNEL4) &&
                ((args[0] < 0) || (args[0] > 2))) {
                rc = RM_ERR_PARAM;
            } else if ((args[0] == PM_OUT_ALL) ||
                       ((args[0] >= 0) && (args[0] <= 2))) {
                uint8_t payload[3] = {0u, 0u, 0u};

                if (args[0] == PM_OUT_ALL) {
                    uint8_t ch;
                    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
                        payload[ch] = (uint8_t)args[1];
                    }
                } else {
                    payload[args[0]] = (uint8_t)args[1];
                }
                rc = pm_commands_dispatch(shell->ctx, PM_CMD_POWER_CTRL,
                                          payload, sizeof(payload));
            } else if ((args[0] == PM_OUT_CHANNEL4) &&
                       (args[1] == PM_OUT_ON) &&
                       (shell->ctx->prot != NULL) &&
                       shell->ctx->prot->comm_lost) {
                /* The maintenance path must not re-enable an output after
                 * the communication watchdog forced everything off. */
                rc = RM_ERR_STATE;
            } else {
                rc = pm_output_set(shell->ctx->out, (uint8_t)args[0],
                                   (uint8_t)args[1]);
            }
        }
        break;
    case PM_DBG_POWER_MEASURE:
        rc = (shell->ctx == NULL) ? RM_ERR_STATE
                                  : pm_commands_send_1805(shell->ctx);
        break;
    case PM_DBG_COMM_TEST_START:
        if ((argc < 3u) || (shell->ctx == NULL) ||
            (shell->ctx->autotest == NULL) || (args == NULL)) {
            rc = RM_ERR_PARAM;
        } else {
            rc = pm_autotest_comm_start(shell->ctx->autotest,
                                        (uint16_t)args[0], (uint16_t)args[1],
                                        (uint16_t)args[2]);
        }
        break;
    case PM_DBG_CALIB_SAMPLE:
        if ((argc < 2u) || (shell->ctx == NULL) || (shell->ctx->power == NULL) ||
            (args == NULL) || (args[0] < 0) || (args[0] > 2)) {
            rc = RM_ERR_PARAM;
        } else {
            rc = pm_power_calib_sample(shell->ctx->power, (unsigned)args[0],
                                       (float)args[1]);
        }
        break;
    case PM_DBG_CALIB_CAL:
        if ((argc < 1u) || (shell->ctx == NULL) || (shell->ctx->power == NULL) ||
            (args == NULL) || (args[0] < 0) || (args[0] > 2)) {
            rc = RM_ERR_PARAM;
        } else {
            rc = pm_power_calib_calc(shell->ctx->power, (unsigned)args[0]);
        }
        break;
    case PM_DBG_PROTECT_TRIGGER:
        if ((argc < 1u) || (shell->ctx == NULL) || (shell->ctx->out == NULL) ||
            (args == NULL) || (args[0] < 0) || (args[0] > 2)) {
            rc = RM_ERR_PARAM;
        } else {
            rc = pm_output_trigger(shell->ctx->out, (unsigned)args[0]);
        }
        break;
    default:
        rc = RM_ERR_UNSUPPORTED;
        break;
    }
    written = snprintf(text, sizeof(text), "fid %u: %d\r\n", (unsigned)fid,
                       (int)rc);
    if (written >= 0) {
        pm_shell_write(shell, text);
    }
    return rc;
}

rm_err_t pm_shell_execute(pm_shell_t *shell, const char *line)
{
    char buffer[PM_SHELL_LINE_MAX];
    char *argv[PM_SHELL_MAX_ARGS];
    size_t argc;
    size_t i;

    if ((shell == NULL) || (line == NULL)) {
        return RM_ERR_PARAM;
    }
    if (strlen(line) >= sizeof(buffer)) {
        return RM_ERR_OVERFLOW;
    }
    (void)snprintf(buffer, sizeof(buffer), "%s", line);
    argc = pm_shell_tokenize(buffer, argv, PM_SHELL_MAX_ARGS);
    if (argc == 0u) {
        return RM_OK;
    }
    if ((strcmp(argv[0], "help") == 0) || (strcmp(argv[0], "?") == 0)) {
        pm_shell_help(shell);
        return RM_OK;
    }
    if (strcmp(argv[0], "password") == 0) {
        return pm_shell_generate_password(shell);
    }
    if (strcmp(argv[0], "protect") == 0) {
        if (argc < 2u) {
            return RM_ERR_PARAM;
        }
        return pm_shell_auth(shell, argv[1]);
    }
    if (strcmp(argv[0], "hex") == 0) {
        shell->mode = 1u;
        pm_shell_write(shell, "HEX mode!\r\n");
        return RM_OK;
    }
    if (strcmp(argv[0], "dec") == 0) {
        shell->mode = 0u;
        pm_shell_write(shell, "DEC mode!\r\n");
        return RM_OK;
    }
    if (strcmp(argv[0], "read") == 0) {
        return (argc < 2u) ? RM_ERR_PARAM : pm_shell_read(shell, argv[1]);
    }
    if (strcmp(argv[0], "set") == 0) {
        return pm_shell_set(shell, argv, argc);
    }
    for (i = 0u; i < RM_ARRAY_SIZE(k_debug_names); ++i) {
        if (strcmp(argv[0], k_debug_names[i].name) == 0) {
            int32_t args[PM_SHELL_MAX_ARGS];
            size_t arg_count = argc - 1u;
            size_t j;

            if (arg_count > RM_ARRAY_SIZE(args)) {
                return RM_ERR_PARAM;
            }
            for (j = 0u; j < arg_count; ++j) {
                if (!pm_shell_parse_i32(argv[j + 1u], &args[j])) {
                    return RM_ERR_PARAM;
                }
            }
            return pm_shell_debug_exec(shell, k_debug_names[i].fid, args,
                                       arg_count);
        }
    }
    pm_shell_write(shell, "cmd not found!\r\n");
    return RM_ERR_NOT_FOUND;
}

rm_err_t pm_shell_feed(pm_shell_t *shell, const uint8_t *data, size_t len)
{
    size_t i;
    rm_err_t result = RM_OK;

    if ((shell == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < len; ++i) {
        uint8_t byte = data[i];

        if ((byte == (uint8_t)'\r') || (byte == (uint8_t)'\n')) {
            if (shell->overflow) {
                result = RM_ERR_OVERFLOW;
            } else {
                shell->line[shell->line_len] = '\0';
                if (pm_shell_execute(shell, (const char *)shell->line) != RM_OK) {
                    result = result == RM_OK ? RM_ERR_PARAM : result;
                }
            }
            shell->line_len = 0u;
            shell->overflow = false;
        } else if ((byte == (uint8_t)'\b') || (byte == PM_SHELL_KEY_DEL)) {
            if (shell->line_len != 0u) {
                shell->line_len--;
            }
        } else if (shell->line_len < (PM_SHELL_LINE_MAX - 1u)) {
            shell->line[shell->line_len] = byte;
            shell->line_len++;
        } else {
            shell->overflow = true;
        }
    }
    return result;
}
