#ifndef PM_PARAMS_H
#define PM_PARAMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "pm/pm_power_sample.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* EasyFlash env keys, preserved verbatim from the reference image. */
#define PM_PARAM_KEY_POWER_AUTO "power_auto"
#define PM_PARAM_KEY_CH0 "ch0"
#define PM_PARAM_KEY_CH1 "ch1"
#define PM_PARAM_KEY_CH2 "ch2"
#define PM_PARAM_KEY_FACTORY_FG "factory_fg"
#define PM_PARAM_KEY_CHEAKIN_INFO "cheakin_info"
#define PM_PARAM_KEY_EZFLASH "ezflash"

#define PM_POWER_AUTO_SIZE 0x25u
#define PM_POWER_AUTO_MAGIC 0xA5u
#define PM_POWER_AUTO_MAGIC_OFF 0x22u
#define PM_POWER_AUTO_DEFAULTS_OFF 0x21u
#define PM_POWER_AUTO_BACKUP_OFF 0x23u
#define PM_POWER_AUTO_FACTORY_OFF 0x24u
#define PM_POWER_AUTO_PARAMS_OFF 0x09u
#define PM_POWER_AUTO_PARAM_COUNT 6u

#define PM_FACTORY_FG_CHAR 0x24u /* '$' */
#define PM_FACTORY_FG_SIZE 4u
#define PM_CHEAKIN_INFO_SIZE 17u
#define PM_EZFLASH_MAX 64u

#define PM_POWER_AUTO_DEFAULT_HIGH 80.0f
#define PM_POWER_AUTO_DEFAULT_LOW 60.0f

/* Byte-exact 0x25-byte power_auto payload (packed through accessors so the
 * layout never depends on compiler padding). */
typedef struct pm_power_auto {
    uint8_t raw[PM_POWER_AUTO_SIZE];
} pm_power_auto_t;

RM_STATIC_ASSERT(sizeof(pm_power_auto_t) == PM_POWER_AUTO_SIZE,
                 "power_auto must be 0x25 bytes");

typedef struct pm_params {
    const pm_hal_t *hal;
    pm_power_auto_t power_auto;
    bool power_auto_busy;
    pm_power_calib_t cal[PM_POWER_CHANNELS];
    uint32_t factory_fg;
    uint8_t cheakin_info[PM_CHEAKIN_INFO_SIZE];
    uint8_t ezflash[PM_EZFLASH_MAX];
    size_t ezflash_len;
    uint32_t local_addr_type;
    uint32_t local_addr_id;
} pm_params_t;

void pm_params_init(pm_params_t *p, const pm_hal_t *hal, uint32_t local_addr_type,
                    uint32_t local_addr_id);
rm_err_t pm_params_load_all(pm_params_t *p);
rm_err_t pm_params_load_power_auto(pm_params_t *p);
rm_err_t pm_params_save_power_auto(pm_params_t *p);
rm_err_t pm_params_save_power_auto_value(pm_params_t *p,
                                         const pm_power_auto_t *value);
/* Serialized commit used by the threshold transaction. */
rm_err_t pm_params_commit_power_auto(pm_params_t *p,
                                     const pm_power_auto_t *value);
void pm_params_release_power_auto(pm_params_t *p);
void pm_power_auto_defaults(pm_power_auto_t *pa, uint32_t addr_type,
                            uint32_t addr_id);

uint32_t pm_power_auto_addr0(const pm_power_auto_t *pa);
uint32_t pm_power_auto_addr1(const pm_power_auto_t *pa);
void pm_power_auto_set_addr(pm_power_auto_t *pa, uint32_t addr_type, uint32_t addr_id);
float pm_power_auto_param(const pm_power_auto_t *pa, unsigned index);
rm_err_t pm_power_auto_set_param(pm_power_auto_t *pa, unsigned index, float value);
uint8_t pm_power_auto_magic(const pm_power_auto_t *pa);
uint8_t pm_power_auto_factory_fg(const pm_power_auto_t *pa);
uint8_t pm_power_auto_backup_flag(const pm_power_auto_t *pa);

const char *pm_params_channel_key(unsigned ch);
rm_err_t pm_params_load_channel(pm_params_t *p, unsigned ch, pm_power_calib_t *out);
rm_err_t pm_params_save_channel(pm_params_t *p, unsigned ch,
                                const pm_power_calib_t *cal);

rm_err_t pm_params_get_factory_fg(pm_params_t *p, uint32_t *value);
rm_err_t pm_params_set_factory_fg(pm_params_t *p, uint32_t value);
rm_err_t pm_params_get_cheakin_info(pm_params_t *p, uint8_t out[PM_CHEAKIN_INFO_SIZE]);
rm_err_t pm_params_set_cheakin_info(pm_params_t *p,
                                    const uint8_t info[PM_CHEAKIN_INFO_SIZE]);
rm_err_t pm_params_get_ezflash(pm_params_t *p, uint8_t *buf, size_t cap,
                               size_t *out_len);
rm_err_t pm_params_set_ezflash(pm_params_t *p, const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* PM_PARAMS_H */
