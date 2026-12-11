#include "pm/pm_params.h"

#include <string.h>

#include "rm/core/endian.h"

void pm_power_auto_defaults(pm_power_auto_t *pa, uint32_t addr_type,
                            uint32_t addr_id)
{
    static const float k_defaults[PM_POWER_AUTO_PARAM_COUNT] = {
        PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW,
        PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW,
        PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW
    };
    unsigned i;

    if (pa == NULL) {
        return;
    }
    (void)memset(pa->raw, 0, sizeof(pa->raw));
    rm_put_le32(&pa->raw[0], addr_type);
    rm_put_le32(&pa->raw[4], addr_id);
    pa->raw[8] = 0u;
    for (i = 0u; i < PM_POWER_AUTO_PARAM_COUNT; ++i) {
        rm_put_le_f32(&pa->raw[PM_POWER_AUTO_PARAMS_OFF + (i * 4u)], k_defaults[i]);
    }
    pa->raw[PM_POWER_AUTO_DEFAULTS_OFF] = 1u;
    pa->raw[PM_POWER_AUTO_MAGIC_OFF] = (uint8_t)PM_POWER_AUTO_MAGIC;
    pa->raw[PM_POWER_AUTO_BACKUP_OFF] = 0u;
    pa->raw[PM_POWER_AUTO_FACTORY_OFF] = (uint8_t)PM_FACTORY_FG_CHAR;
}

uint32_t pm_power_auto_addr0(const pm_power_auto_t *pa)
{
    return (pa == NULL) ? 0u : rm_get_le32(&pa->raw[0]);
}

uint32_t pm_power_auto_addr1(const pm_power_auto_t *pa)
{
    return (pa == NULL) ? 0u : rm_get_le32(&pa->raw[4]);
}

void pm_power_auto_set_addr(pm_power_auto_t *pa, uint32_t addr_type, uint32_t addr_id)
{
    if (pa == NULL) {
        return;
    }
    rm_put_le32(&pa->raw[0], addr_type);
    rm_put_le32(&pa->raw[4], addr_id);
}

float pm_power_auto_param(const pm_power_auto_t *pa, unsigned index)
{
    if ((pa == NULL) || (index >= PM_POWER_AUTO_PARAM_COUNT)) {
        return 0.0f;
    }
    return rm_get_le_f32(&pa->raw[PM_POWER_AUTO_PARAMS_OFF + (index * 4u)]);
}

rm_err_t pm_power_auto_set_param(pm_power_auto_t *pa, unsigned index, float value)
{
    if ((pa == NULL) || (index >= PM_POWER_AUTO_PARAM_COUNT)) {
        return RM_ERR_PARAM;
    }
    rm_put_le_f32(&pa->raw[PM_POWER_AUTO_PARAMS_OFF + (index * 4u)], value);
    return RM_OK;
}

uint8_t pm_power_auto_magic(const pm_power_auto_t *pa)
{
    return (pa == NULL) ? 0u : pa->raw[PM_POWER_AUTO_MAGIC_OFF];
}

uint8_t pm_power_auto_factory_fg(const pm_power_auto_t *pa)
{
    return (pa == NULL) ? 0u : pa->raw[PM_POWER_AUTO_FACTORY_OFF];
}

uint8_t pm_power_auto_backup_flag(const pm_power_auto_t *pa)
{
    return (pa == NULL) ? 0u : pa->raw[PM_POWER_AUTO_BACKUP_OFF];
}

void pm_params_init(pm_params_t *p, const pm_hal_t *hal, uint32_t local_addr_type,
                    uint32_t local_addr_id)
{
    if (p == NULL) {
        return;
    }
    (void)memset(p, 0, sizeof(*p));
    p->hal = hal;
    p->local_addr_type = local_addr_type;
    p->local_addr_id = local_addr_id;
    pm_power_auto_defaults(&p->power_auto, local_addr_type, local_addr_id);
}

rm_err_t pm_params_save_power_auto_value(pm_params_t *p,
                                         const pm_power_auto_t *value)
{
    if ((p == NULL) || (value == NULL)) {
        return RM_ERR_PARAM;
    }
    if (p->power_auto_busy) {
        return RM_ERR_BUSY;
    }
    p->power_auto_busy = true;
    {
        rm_err_t rc = pm_hal_env_set(p->hal, PM_PARAM_KEY_POWER_AUTO,
                                     value->raw, PM_POWER_AUTO_SIZE);

        p->power_auto_busy = false;
        return rc;
    }
}

rm_err_t pm_params_commit_power_auto(pm_params_t *p,
                                     const pm_power_auto_t *value)
{
    rm_err_t rc;

    if ((p == NULL) || (value == NULL)) {
        return RM_ERR_PARAM;
    }
    if (p->power_auto_busy) {
        return RM_ERR_BUSY;
    }
    p->power_auto_busy = true;
    rc = pm_hal_env_set(p->hal, PM_PARAM_KEY_POWER_AUTO, value->raw,
                        PM_POWER_AUTO_SIZE);
    if (rc == RM_OK) {
        p->power_auto = *value;
        /* Hold the lock across the three-channel live installation; the
         * caller releases after all channels are published. */
    } else {
        p->power_auto_busy = false;
    }
    return rc;
}

void pm_params_release_power_auto(pm_params_t *p)
{
    if (p != NULL) {
        p->power_auto_busy = false;
    }
}

rm_err_t pm_params_save_power_auto(pm_params_t *p)
{
    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    return pm_params_save_power_auto_value(p, &p->power_auto);
}

rm_err_t pm_params_load_power_auto(pm_params_t *p)
{
    uint8_t buf[PM_POWER_AUTO_SIZE];
    size_t got = 0u;
    bool dirty = false;
    rm_err_t rc;

    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_env_get(p->hal, PM_PARAM_KEY_POWER_AUTO, buf, sizeof(buf), &got);
    if ((rc != RM_OK) || (got != PM_POWER_AUTO_SIZE)) {
        pm_power_auto_defaults(&p->power_auto, p->local_addr_type, p->local_addr_id);
        if (rc == RM_ERR_NOT_FOUND) {
            return pm_params_save_power_auto(p);
        }
        return (rc == RM_OK) ? RM_ERR_LEN : rc; /* keep defaults only */
    }
    (void)memcpy(p->power_auto.raw, buf, PM_POWER_AUTO_SIZE);

    if ((pm_power_auto_magic(&p->power_auto) != (uint8_t)PM_POWER_AUTO_MAGIC) ||
        (pm_power_auto_addr0(&p->power_auto) != p->local_addr_type) ||
        (pm_power_auto_addr1(&p->power_auto) != p->local_addr_id)) {
        /* Preserve firmware repair order: address words, magic, default flag. */
        pm_power_auto_set_addr(&p->power_auto, p->local_addr_type, p->local_addr_id);
        p->power_auto.raw[PM_POWER_AUTO_MAGIC_OFF] = (uint8_t)PM_POWER_AUTO_MAGIC;
        p->power_auto.raw[PM_POWER_AUTO_DEFAULTS_OFF] = 0u;
        p->power_auto.raw[8] = 0u;
        dirty = true;
    }
    if (p->power_auto.raw[PM_POWER_AUTO_FACTORY_OFF] != (uint8_t)PM_FACTORY_FG_CHAR) {
        p->power_auto.raw[PM_POWER_AUTO_BACKUP_OFF] = 1u;
        p->power_auto.raw[PM_POWER_AUTO_FACTORY_OFF] = (uint8_t)PM_FACTORY_FG_CHAR;
        dirty = true;
    }
    if (p->power_auto.raw[PM_POWER_AUTO_DEFAULTS_OFF] != 1u) {
        unsigned i;
        static const float k_defaults[PM_POWER_AUTO_PARAM_COUNT] = {
            PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW,
            PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW,
            PM_POWER_AUTO_DEFAULT_HIGH, PM_POWER_AUTO_DEFAULT_LOW
        };
        for (i = 0u; i < PM_POWER_AUTO_PARAM_COUNT; ++i) {
            rm_put_le_f32(&p->power_auto.raw[PM_POWER_AUTO_PARAMS_OFF + (i * 4u)],
                          k_defaults[i]);
        }
        p->power_auto.raw[PM_POWER_AUTO_DEFAULTS_OFF] = 1u;
        dirty = true;
    }
    if (dirty) {
        return pm_params_save_power_auto(p);
    }
    return RM_OK;
}

const char *pm_params_channel_key(unsigned ch)
{
    switch (ch) {
    case 0u:
        return PM_PARAM_KEY_CH0;
    case 1u:
        return PM_PARAM_KEY_CH1;
    case 2u:
        return PM_PARAM_KEY_CH2;
    default:
        return NULL;
    }
}

rm_err_t pm_params_load_channel(pm_params_t *p, unsigned ch, pm_power_calib_t *out)
{
    const char *key;
    size_t got = 0u;
    rm_err_t rc;

    if ((p == NULL) || (out == NULL)) {
        return RM_ERR_PARAM;
    }
    key = pm_params_channel_key(ch);
    if (key == NULL) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_env_get(p->hal, key, out, sizeof(*out), &got);
    if ((rc == RM_OK) && (got == sizeof(*out))) {
        p->cal[ch] = *out;
        return RM_OK;
    }
    pm_power_calib_defaults(out);
    p->cal[ch] = *out;
    if (rc == RM_ERR_NOT_FOUND) {
        return pm_params_save_channel(p, ch, out);
    }
    return (rc == RM_OK) ? RM_ERR_LEN : rc; /* keep default in RAM only */
}

rm_err_t pm_params_save_channel(pm_params_t *p, unsigned ch,
                                const pm_power_calib_t *cal)
{
    const char *key;

    if ((p == NULL) || (cal == NULL)) {
        return RM_ERR_PARAM;
    }
    key = pm_params_channel_key(ch);
    if (key == NULL) {
        return RM_ERR_PARAM;
    }
    p->cal[ch] = *cal;
    return pm_hal_env_set(p->hal, key, cal, sizeof(*cal));
}

rm_err_t pm_params_get_factory_fg(pm_params_t *p, uint32_t *value)
{
    uint8_t buf[PM_FACTORY_FG_SIZE];
    size_t got = 0u;
    rm_err_t rc;

    if ((p == NULL) || (value == NULL)) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_env_get(p->hal, PM_PARAM_KEY_FACTORY_FG, buf, sizeof(buf), &got);
    if ((rc != RM_OK) || (got != PM_FACTORY_FG_SIZE)) {
        p->factory_fg = 0u;
        *value = 0u;
        return RM_ERR_NOT_FOUND;
    }
    p->factory_fg = rm_get_le32(buf);
    *value = p->factory_fg;
    return RM_OK;
}

rm_err_t pm_params_set_factory_fg(pm_params_t *p, uint32_t value)
{
    uint8_t buf[PM_FACTORY_FG_SIZE];

    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    p->factory_fg = value;
    rm_put_le32(buf, value);
    return pm_hal_env_set(p->hal, PM_PARAM_KEY_FACTORY_FG, buf, sizeof(buf));
}

rm_err_t pm_params_get_cheakin_info(pm_params_t *p, uint8_t out[PM_CHEAKIN_INFO_SIZE])
{
    size_t got = 0u;
    rm_err_t rc;

    if ((p == NULL) || (out == NULL)) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_env_get(p->hal, PM_PARAM_KEY_CHEAKIN_INFO, out, PM_CHEAKIN_INFO_SIZE,
                        &got);
    if ((rc != RM_OK) || (got != PM_CHEAKIN_INFO_SIZE)) {
        (void)memset(out, 0, PM_CHEAKIN_INFO_SIZE);
        return RM_ERR_NOT_FOUND;
    }
    (void)memcpy(p->cheakin_info, out, PM_CHEAKIN_INFO_SIZE);
    return RM_OK;
}

rm_err_t pm_params_set_cheakin_info(pm_params_t *p,
                                    const uint8_t info[PM_CHEAKIN_INFO_SIZE])
{
    if ((p == NULL) || (info == NULL)) {
        return RM_ERR_PARAM;
    }
    (void)memcpy(p->cheakin_info, info, PM_CHEAKIN_INFO_SIZE);
    return pm_hal_env_set(p->hal, PM_PARAM_KEY_CHEAKIN_INFO, info,
                          PM_CHEAKIN_INFO_SIZE);
}

rm_err_t pm_params_get_ezflash(pm_params_t *p, uint8_t *buf, size_t cap,
                               size_t *out_len)
{
    size_t got = 0u;
    rm_err_t rc;

    if ((p == NULL) || (buf == NULL) || (out_len == NULL)) {
        return RM_ERR_PARAM;
    }
    rc = pm_hal_env_get(p->hal, PM_PARAM_KEY_EZFLASH, buf, cap, &got);
    if (rc != RM_OK) {
        *out_len = 0u;
        return rc;
    }
    if (got > PM_EZFLASH_MAX) {
        got = PM_EZFLASH_MAX;
    }
    (void)memcpy(p->ezflash, buf, got);
    p->ezflash_len = got;
    *out_len = got;
    return RM_OK;
}

rm_err_t pm_params_set_ezflash(pm_params_t *p, const uint8_t *buf, size_t len)
{
    if ((p == NULL) || (buf == NULL) || (len > PM_EZFLASH_MAX)) {
        return RM_ERR_PARAM;
    }
    (void)memcpy(p->ezflash, buf, len);
    p->ezflash_len = len;
    return pm_hal_env_set(p->hal, PM_PARAM_KEY_EZFLASH, buf, len);
}

rm_err_t pm_params_load_all(pm_params_t *p)
{
    rm_err_t rc;
    unsigned ch;

    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    rc = pm_params_load_power_auto(p);
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        rm_err_t one = pm_params_load_channel(p, ch, &p->cal[ch]);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    (void)pm_params_get_factory_fg(p, &p->factory_fg);
    return rc;
}
