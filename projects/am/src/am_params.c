#include "am/am_params.h"

#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"

/* Last reserved user-record byte, used as an A/B generation counter. */
#define AM_PARAMS_GEN_OFF 0xDFu

/*
 * Record CRC coverage: every byte of the 0xE0 user record except the two CRC
 * bytes themselves (0x19..0x1A).  The original factory record CRC covers the
 * first 0x44 bytes with the CRC stored at +0x42; that convention is kept for
 * the factory page.
 */
uint16_t am_params_record_crc(const am_params_record_t *rec)
{
    uint16_t crc;
    const uint8_t *bytes = (const uint8_t *)rec;
    size_t tail_off = (size_t)offsetof(am_params_record_t, reserved0);

    if (rec == NULL) {
        return UINT16_MAX; /* invalid-CRC sentinel */
    }
    crc = rm_crc16_calc(bytes, 0x19u, (uint16_t)AM_PARAMS_CRC16_SEED);
    crc = rm_crc16_calc(bytes + tail_off,
                        sizeof(am_params_record_t) - tail_off, crc);
    return crc;
}

void am_params_record_crc_update(am_params_record_t *rec)
{
    uint16_t crc;
    uint8_t *bytes;

    if (rec == NULL) {
        return;
    }
    bytes = (uint8_t *)rec;
    crc = am_params_record_crc(rec);
    bytes[offsetof(am_params_record_t, crc16)] = (uint8_t)(crc & 0xFFu);
    bytes[offsetof(am_params_record_t, crc16) + 1u] = (uint8_t)(crc >> 8);
}

uint16_t am_params_factory_crc(const am_params_factory_t *fac)
{
    if (fac == NULL) {
        return UINT16_MAX; /* invalid-CRC sentinel */
    }
    return rm_crc16_calc(fac, 0x42u, (uint16_t)AM_PARAMS_CRC16_SEED);
}

static uint16_t am_params_stored_crc(const am_params_record_t *rec)
{
    return rm_get_le16(rec->crc16);
}

static uint16_t am_params_factory_stored_crc(const am_params_factory_t *fac)
{
    return rm_get_le16(fac->crc16);
}

static bool am_params_float_is_finite(float v)
{
    return v == v;
}

static bool am_params_structural_ok(const am_params_record_t *rec)
{
    unsigned i;
    float beat;
    float var;

    /* The protocol CAN address is 0x140+group and the reference 0x1005
     * accepts a full byte, so group is not limited to 0..15. */
    for (i = 0u; i < 4u; ++i) {
        if (rec->armor_state[i] > 2u) {
            return false;
        }
        if (!am_params_float_is_finite(rec->channel_scale[i]) ||
            !am_params_float_is_finite(rec->channel_offset[i])) {
            return false;
        }
    }
    beat = rm_get_le_f32(rec->beat_bias);
    if (!((beat >= 1.0f) && (beat < 7.0f))) {
        return false;
    }
    var = rec->variance_threshold;
    if (!am_params_float_is_finite(var) || !(var > 0.0f) ||
        !(var < 1.0e9f)) {
        return false;
    }
    return true;
}

bool am_params_validate_record(const am_params_record_t *rec,
                               const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    if (rec == NULL) {
        return false;
    }
    if ((rec->magic0 != AM_PARAMS_MAGIC0) ||
        (rec->magic1 != AM_PARAMS_MAGIC1) ||
        (rec->magic2 != AM_PARAMS_MAGIC2) ||
        (rec->magic3 != AM_PARAMS_MAGIC3)) {
        return false;
    }
    if ((uid != NULL) && (memcmp(rec->uid, uid, AM_PARAMS_UID_SIZE) != 0)) {
        return false;
    }
    if (am_params_stored_crc(rec) != am_params_record_crc(rec)) {
        return false;
    }
    return am_params_structural_ok(rec);
}

bool am_params_validate_factory(const am_params_factory_t *fac,
                                const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    if (fac == NULL) {
        return false;
    }
    if ((fac->magic0 != AM_PARAMS_MAGIC0) ||
        (fac->magic1 != AM_PARAMS_MAGIC1) ||
        (fac->magic2 != AM_PARAMS_MAGIC2) ||
        (fac->magic3 != AM_PARAMS_MAGIC3)) {
        return false;
    }
    if ((uid != NULL) && (memcmp(fac->uid, uid, AM_PARAMS_UID_SIZE) != 0)) {
        return false;
    }
    return am_params_factory_stored_crc(fac) == am_params_factory_crc(fac);
}

void am_params_fill_defaults(am_params_record_t *rec,
                             const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    unsigned i;
    static const uint8_t zero_uid[AM_PARAMS_UID_SIZE] = {0u};

    if (rec == NULL) {
        return;
    }
    memset(rec, 0, sizeof(*rec));
    rec->magic0 = AM_PARAMS_MAGIC0;
    rec->magic1 = AM_PARAMS_MAGIC1;
    rec->group = (uint8_t)AM_PARAMS_DEFAULT_GROUP;
    rm_put_le32(rec->config_word, 0x00FF0000u); /* brightness byte at +0x0B */
    memcpy(rec->uid, (uid != NULL) ? uid : zero_uid, AM_PARAMS_UID_SIZE);
    for (i = 0u; i < 4u; ++i) {
        rec->channel_scale[i] = 1.0f;
        rec->channel_offset[i] = 0.0f;
        rec->armor_state[i] = 0u;
    }
    rec->magic2 = AM_PARAMS_MAGIC2;
    rec->variance_threshold = AM_PARAMS_DEFAULT_VARIANCE_THRESHOLD;
    rec->robot_type = 0xFFu;
    rec->robot_id = 0xFFu;
    rm_put_le_f32(rec->beat_bias, AM_PARAMS_DEFAULT_BEAT_BIAS);
    rm_put_le_f32(rec->threshold_low, AM_PARAMS_DEFAULT_THRESHOLD_LOW);
    rm_put_le_f32(rec->threshold, AM_PARAMS_DEFAULT_THRESHOLD);
    rm_put_le32(rec->attack_params, AM_PARAMS_ATTACK_MAGIC);
    rec->attack_params[4] = 1u;
    rec->magic3 = AM_PARAMS_MAGIC3;
    am_params_record_crc_update(rec);
}

void am_params_fill_factory(am_params_factory_t *fac,
                            const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    am_params_record_t template_rec;

    if (fac == NULL) {
        return;
    }
    am_params_fill_defaults(&template_rec, uid);
    memset(fac, 0, sizeof(*fac));
    fac->magic0 = AM_PARAMS_MAGIC0;
    fac->magic1 = AM_PARAMS_MAGIC1;
    memcpy(fac->defaults,
           (const uint8_t *)&template_rec +
               offsetof(am_params_record_t, group),
           0x20u);
    if (uid != NULL) {
        memcpy(fac->uid, uid, AM_PARAMS_UID_SIZE);
    }
    fac->magic2 = AM_PARAMS_MAGIC2;
    fac->magic3 = AM_PARAMS_MAGIC3;
    {
        uint16_t crc = am_params_factory_crc(fac);
        rm_put_le16(fac->crc16, crc);
    }
}

static const uint8_t *am_params_uid_ptr(const am_params_t *p)
{
    return p->has_uid ? p->device_uid : NULL;
}

/* Original user-page layout: magic0/magic1 at +0/+4, UID at +0x28, CRC16 at
 * +0x42 over 0x42 bytes.  The factory page carries the extra magic2/magic3 at
 * +0x44/+0x48; the user page uses those bytes for live fields. */
static bool am_params_native_valid(const uint8_t raw[AM_PARAMS_USER_SIZE],
                                   const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    uint16_t stored;
    uint16_t calc;

    if ((rm_get_le32(&raw[0x00]) != AM_PARAMS_MAGIC0) ||
        (rm_get_le32(&raw[0x04]) != AM_PARAMS_MAGIC1)) {
        return false;
    }
    if ((uid != NULL) && (memcmp(&raw[0x28], uid, AM_PARAMS_UID_SIZE) != 0)) {
        return false;
    }
    stored = rm_get_le16(&raw[0x42]);
    calc = rm_crc16_calc(raw, 0x42u, (uint16_t)AM_PARAMS_CRC16_SEED);
    /* The CRC is also the commit marker for our staged writer: a page whose
     * header CRC does not match is not published. */
    return stored == calc;
}

rm_err_t am_params_load(am_params_t *p)
{
    const uint8_t *uid;
    rm_err_t read_err;
    bool user_ok = false;
    bool factory_ok = false;
    am_params_factory_t factory;
    rm_err_t save_err;
    uint8_t backup[AM_PARAMS_USER_SIZE];
    bool from_backup = false;

    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    uid = am_params_uid_ptr(p);
    memset(&factory, 0, sizeof(factory));

    if ((p->hal != NULL) && (p->hal->flash_read_page != NULL)) {
        read_err = p->hal->flash_read_page(p->hal->ctx, AM_FLASH_PAGE_USER,
                                           0u, &p->record,
                                           sizeof(p->record));
        if (read_err == RM_OK) {
            user_ok = am_params_validate_record(&p->record, uid);
        } else {
            /* A transient read failure must not overwrite the user page. */
            return read_err;
        }
    }

    if (user_ok) {
        p->loaded = true;
        p->defaults_applied = false;
        return RM_OK;
    }

    /* Pick the newer of the user page and its commit backup.  The backup is
     * written first, so an interrupted user-page erase leaves the new record
     * there with a higher generation and it wins at boot. */
    if ((p->hal != NULL) && (p->hal->flash_read_page != NULL) &&
        (p->hal->flash_read_page(p->hal->ctx, AM_FLASH_PAGE_USER_BACKUP, 0u,
                                 backup, sizeof(backup)) == RM_OK) &&
        am_params_native_valid(backup, uid)) {
        bool user_native = am_params_native_valid(
            (const uint8_t *)&p->record, uid);

        if (!user_native ||
            ((int8_t)(backup[AM_PARAMS_GEN_OFF] -
                      ((const uint8_t *)&p->record)[AM_PARAMS_GEN_OFF]) > 0)) {
            memcpy(&p->record, backup, sizeof(backup));
            from_backup = true;
        }
    }

    /* Accept a page written by the original firmware without rewriting it.
     * Only fields with confirmed offsets are migrated; the flash image stays
     * untouched until a compatible writer exists. */
    if (am_params_native_valid((const uint8_t *)&p->record, uid)) {
        uint8_t raw[AM_PARAMS_USER_SIZE];

        memcpy(raw, &p->record, sizeof(raw));
        memcpy(p->native_raw, raw, sizeof(raw));
        am_params_fill_defaults(&p->record, uid);
        p->record.group = raw[0x08];
        p->record.robot_type = raw[0x45];
        p->record.robot_id = raw[0x46];
        /* The 0x05/0x06 command word occupies +0x09..+0x0C in the native
         * page (byte 2 is the documented brightness). */
        memcpy(p->record.config_word, &raw[0x09], 4u);
        memcpy(p->record.armor_state, &raw[0x47], 4u);
        memcpy(p->record.beat_bias, &raw[0x4B], 4u);
        memcpy(p->record.threshold_low, &raw[0x4F], 4u);
        memcpy(p->record.threshold, &raw[0x53], 4u);
        memcpy(p->record.led_config, &raw[0x57],
               sizeof(p->record.led_config));
        memcpy(p->record.attack_params, &raw[0x87],
               sizeof(p->record.attack_params));
        p->loaded = true;
        p->defaults_applied = false;
        p->native_layout = true;
        (void)from_backup;
        return RM_OK;
    }

    am_params_fill_defaults(&p->record, uid);
    if ((p->hal != NULL) && (p->hal->flash_read_page != NULL) &&
        (p->hal->flash_read_page(p->hal->ctx, AM_FLASH_PAGE_FACTORY, 0u,
                                 &factory, sizeof(factory)) == RM_OK)) {
        factory_ok = am_params_validate_factory(&factory, uid);
    }
    if (factory_ok) {
        memcpy((uint8_t *)&p->record + offsetof(am_params_record_t, group),
               factory.defaults, sizeof(factory.defaults));
        if (p->has_uid) {
            memcpy(p->record.uid, p->device_uid, AM_PARAMS_UID_SIZE);
        }
        am_params_record_crc_update(&p->record);
    }

    p->loaded = true;
    p->defaults_applied = true;

    /* Persist the repaired record; a missing flash backend is not fatal for
     * an in-memory default configuration. */
    save_err = am_params_save(p);
    if ((save_err != RM_OK) && (save_err != RM_ERR_UNSUPPORTED)) {
        return save_err;
    }
    return RM_OK;
}

/* Program one staged native page: all bytes except the header CRC, then the
 * CRC last as the commit point. */
static rm_err_t am_params_program_page(am_params_t *p, am_flash_page_t page,
                                       const uint8_t *image, size_t len)
{
    uint8_t commit[2];
    rm_err_t err;

    if ((p == NULL) || (image == NULL) || (len != AM_PARAMS_USER_SIZE) ||
        (p->hal->flash_erase_page == NULL) ||
        (p->hal->flash_write_page_at == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    memcpy(commit, &image[0x42], sizeof(commit));
    err = p->hal->flash_erase_page(p->hal->ctx, page);
    if (err == RM_OK) {
        err = p->hal->flash_write_page_at(p->hal->ctx, page, 0u, image,
                                          0x42u);
    }
    if (err == RM_OK) {
        err = p->hal->flash_write_page_at(p->hal->ctx, page, 0x44u,
                                          &image[0x44u], len - 0x44u);
    }
    if (err == RM_OK) {
        err = p->hal->flash_write_page_at(p->hal->ctx, page, 0x42u, commit,
                                          sizeof(commit));
    }
    return err;
}

rm_err_t am_params_save(am_params_t *p)
{
    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    if ((p->hal == NULL) || (p->hal->flash_write_page == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    if (p->native_layout) {
        uint8_t image[AM_PARAMS_USER_SIZE];
        uint16_t crc;
        rm_err_t err;

        /* Keep the original 0xE0 page layout and update the fields with
         * confirmed offsets instead of writing the reconstruction format.
         * Stage the image so a failed write leaves native_raw (the RAM cache
         * a later save would start from) exactly as Flash still holds it. */
        memcpy(image, p->native_raw, sizeof(image));
        image[0x08] = p->record.group;
        memcpy(&image[0x09], p->record.config_word, 4u);
        /* The reference 0x1500/0x0004 handlers persist robot type/id at
         * +0x45/+0x46. */
        image[0x45] = p->record.robot_type;
        image[0x46] = p->record.robot_id;
        memcpy(&image[0x47], p->record.armor_state, 4u);
        memcpy(&image[0x4B], p->record.beat_bias, 4u);
        memcpy(&image[0x4F], p->record.threshold_low, 4u);
        memcpy(&image[0x53], p->record.threshold, 4u);
        memcpy(&image[0x57], p->record.led_config,
               sizeof(p->record.led_config));
        memcpy(&image[0x87], p->record.attack_params,
               sizeof(p->record.attack_params));
        /* Reserved byte used only by this reconstruction as an A/B commit
         * generation; the reference ignores it. */
        image[AM_PARAMS_GEN_OFF] =
            (uint8_t)(p->native_raw[AM_PARAMS_GEN_OFF] + 1u);
        crc = rm_crc16_calc(image, 0x42u, (uint16_t)AM_PARAMS_CRC16_SEED);
        rm_put_le16(&image[0x42], crc);
        if ((p->hal->flash_erase_page != NULL) &&
            (p->hal->flash_write_page_at != NULL)) {
            uint8_t current[AM_PARAMS_USER_SIZE];
            bool backup_current = false;

            /* Keep one complete committed copy at all times.  First make the
             * backup hold native_raw (the last committed image) if it does
             * not already; then write the new user page; then update the
             * backup.  A failed user write leaves the old backup, and a
             * failed backup update leaves the new user page authoritative. */
            if (p->hal->flash_read_page != NULL) {
                rm_err_t rerr = p->hal->flash_read_page(
                    p->hal->ctx, AM_FLASH_PAGE_USER_BACKUP, 0u, current,
                    sizeof(current));

                if (rerr != RM_OK) {
                    /* The backup may be the only valid copy; a failed read
                     * must not trigger an erase/program of that page. */
                    return rerr;
                }
                if (am_params_native_valid(current, am_params_uid_ptr(p)) &&
                    (memcmp(current, p->native_raw, sizeof(current)) == 0)) {
                    backup_current = true;
                }
            }
            if (!backup_current) {
                err = am_params_program_page(p, AM_FLASH_PAGE_USER_BACKUP,
                                             p->native_raw,
                                             sizeof(p->native_raw));
                if (err != RM_OK) {
                    return err; /* user page untouched */
                }
            }
            err = am_params_program_page(p, AM_FLASH_PAGE_USER, image,
                                         sizeof(image));
            if (err != RM_OK) {
                return err; /* backup still holds the previous record */
            }
            (void)am_params_program_page(p, AM_FLASH_PAGE_USER_BACKUP, image,
                                         sizeof(image));
        } else {
            err = p->hal->flash_write_page(p->hal->ctx, AM_FLASH_PAGE_USER,
                                           image, sizeof(image));
        }
        if (err == RM_OK) {
            memcpy(p->native_raw, image, sizeof(image));
        }
        return err;
    }
    am_params_record_crc_update(&p->record);
    return p->hal->flash_write_page(p->hal->ctx, AM_FLASH_PAGE_USER,
                                    &p->record, sizeof(p->record));
}

rm_err_t am_params_init(am_params_t *p, const am_hal_t *hal,
                        const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    if (p == NULL) {
        return RM_ERR_PARAM;
    }
    memset(p, 0, sizeof(*p));
    p->hal = hal;
    if (uid != NULL) {
        memcpy(p->device_uid, uid, AM_PARAMS_UID_SIZE);
        p->has_uid = true;
    } else if ((hal != NULL) && (hal->uid_read != NULL)) {
        if (hal->uid_read(hal->ctx, p->device_uid) == RM_OK) {
            p->has_uid = true;
        }
    }
    return am_params_load(p);
}

float am_params_channel_scale(const am_params_t *p, uint8_t ch)
{
    if ((p == NULL) || (ch >= 4u)) {
        return 0.0f;
    }
    return p->record.channel_scale[ch];
}

float am_params_channel_offset(const am_params_t *p, uint8_t ch)
{
    if ((p == NULL) || (ch >= 4u)) {
        return 0.0f;
    }
    return p->record.channel_offset[ch];
}

float am_params_variance_threshold(const am_params_t *p)
{
    if (p == NULL) {
        return 0.0f;
    }
    return p->record.variance_threshold;
}

float am_params_beat_bias(const am_params_t *p)
{
    if (p == NULL) {
        return 0.0f;
    }
    return rm_get_le_f32(p->record.beat_bias);
}

float am_params_threshold_low(const am_params_t *p)
{
    if (p == NULL) {
        return 0.0f;
    }
    return rm_get_le_f32(p->record.threshold_low);
}

float am_params_threshold(const am_params_t *p)
{
    if (p == NULL) {
        return 0.0f;
    }
    return rm_get_le_f32(p->record.threshold);
}

void am_params_set_beat_bias(am_params_t *p, float v)
{
    if (p != NULL) {
        rm_put_le_f32(p->record.beat_bias, v);
    }
}

void am_params_set_threshold_low(am_params_t *p, float v)
{
    if (p != NULL) {
        rm_put_le_f32(p->record.threshold_low, v);
    }
}

void am_params_set_threshold(am_params_t *p, float v)
{
    if (p != NULL) {
        rm_put_le_f32(p->record.threshold, v);
    }
}

uint8_t am_params_armor_state(const am_params_t *p, uint8_t ch)
{
    if ((p == NULL) || (ch >= 4u)) {
        return 0u;
    }
    return p->record.armor_state[ch];
}

void am_params_set_armor_state(am_params_t *p, uint8_t ch, uint8_t state)
{
    if ((p != NULL) && (ch < 4u)) {
        p->record.armor_state[ch] = state;
    }
}

uint8_t am_params_brightness(const am_params_t *p)
{
    if (p == NULL) {
        return 0u;
    }
    return p->record.config_word[2];
}

uint32_t am_params_config_word(const am_params_t *p)
{
    if (p == NULL) {
        return 0u;
    }
    return rm_get_le32(p->record.config_word);
}

void am_params_set_config_word(am_params_t *p, uint32_t word)
{
    if (p != NULL) {
        rm_put_le32(p->record.config_word, word);
    }
}
