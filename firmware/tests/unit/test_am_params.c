#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_params.h"
#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "test_am_common.h"

#define USER_PAGE_SIZE AM_PARAMS_USER_SIZE
#define FACTORY_PAGE_SIZE AM_PARAMS_FACTORY_SIZE

static const uint8_t k_uid[AM_PARAMS_UID_SIZE] = {
    0xA0u, 0xA1u, 0xA2u, 0xA3u, 0xA4u, 0xA5u,
    0xA6u, 0xA7u, 0xA8u, 0xA9u, 0xAAu, 0xABu};

typedef struct {
    uint8_t user[USER_PAGE_SIZE];
    uint8_t user_backup[USER_PAGE_SIZE];
    uint8_t factory[FACTORY_PAGE_SIZE];
    bool user_readable;
    bool backup_readable;
    bool factory_readable;
    bool fail_write;
    bool fail_erase;
    bool fail_user_erase;
    int fail_write_at; /* 1-based staged write call; 0 disables */
    unsigned writes;
    unsigned erases;
    unsigned write_at_calls;
    unsigned read_errors;
} flash_mock_t;

static rm_err_t mock_read(void *ctx, am_flash_page_t page, uint32_t offset,
                          void *buf, size_t len)
{
    flash_mock_t *m = (flash_mock_t *)ctx;
    const uint8_t *src;
    size_t capacity;

    if ((page == AM_FLASH_PAGE_USER) ||
        (page == AM_FLASH_PAGE_USER_BACKUP)) {
        bool readable = (page == AM_FLASH_PAGE_USER)
                            ? m->user_readable
                            : m->backup_readable;
        if (!readable) {
            m->read_errors++;
            return RM_ERR_IO;
        }
        src = (page == AM_FLASH_PAGE_USER) ? m->user : m->user_backup;
        capacity = sizeof(m->user);
    } else if (page == AM_FLASH_PAGE_FACTORY) {
        if (!m->factory_readable) {
            m->read_errors++;
            return RM_ERR_IO;
        }
        src = m->factory;
        capacity = sizeof(m->factory);
    } else {
        return RM_ERR_UNSUPPORTED;
    }
    if (((size_t)offset > capacity) ||
        (len > (capacity - (size_t)offset))) {
        return RM_ERR_LEN;
    }
    memcpy(buf, src + offset, len);
    return RM_OK;
}

static rm_err_t mock_write(void *ctx, am_flash_page_t page, const void *data,
                           size_t len)
{
    flash_mock_t *m = (flash_mock_t *)ctx;

    if ((page != AM_FLASH_PAGE_USER) || (len != sizeof(m->user))) {
        return RM_ERR_UNSUPPORTED;
    }
    if (m->fail_write) {
        return RM_ERR_IO;
    }
    memcpy(m->user, data, len);
    m->user_readable = true;
    m->writes++;
    return RM_OK;
}

static rm_err_t mock_erase(void *ctx, am_flash_page_t page)
{
    flash_mock_t *m = (flash_mock_t *)ctx;

    if (page == AM_FLASH_PAGE_USER) {
        if (m->fail_erase || m->fail_user_erase) {
            return RM_ERR_IO;
        }
        memset(m->user, 0xFF, sizeof(m->user));
    } else if (page == AM_FLASH_PAGE_USER_BACKUP) {
        if (m->fail_erase) {
            return RM_ERR_IO;
        }
        memset(m->user_backup, 0xFF, sizeof(m->user_backup));
    } else {
        return RM_ERR_UNSUPPORTED;
    }
    m->user_readable = true;
    m->erases++;
    return RM_OK;
}

static rm_err_t mock_write_at(void *ctx, am_flash_page_t page,
                              uint32_t offset, const void *data, size_t len)
{
    flash_mock_t *m = (flash_mock_t *)ctx;

    if ((page != AM_FLASH_PAGE_USER) &&
        (page != AM_FLASH_PAGE_USER_BACKUP)) {
        return RM_ERR_UNSUPPORTED;
    }
    if ((m->fail_write) || ((m->fail_write_at != 0) &&
                            ((int)(m->write_at_calls + 1u) ==
                             m->fail_write_at))) {
        return RM_ERR_IO;
    }
    if (((size_t)offset > sizeof(m->user)) ||
        (len > (sizeof(m->user) - (size_t)offset))) {
        return RM_ERR_LEN;
    }
    memcpy((page == AM_FLASH_PAGE_USER) ? &m->user[offset]
                                        : &m->user_backup[offset],
           data, len);
    m->user_readable = true;
    m->write_at_calls++;
    return RM_OK;
}

static void mock_init(flash_mock_t *m)
{
    memset(m, 0xFF, sizeof(*m));
    m->user_readable = true;  /* blank page reads as 0xFF */
    m->backup_readable = true;
    m->factory_readable = false;
    m->fail_write = false;
    m->fail_erase = false;
    m->fail_user_erase = false;
    m->fail_write_at = 0;
    m->writes = 0u;
    m->erases = 0u;
    m->write_at_calls = 0u;
    m->read_errors = 0u;
}

static void mock_hal(am_hal_t *hal, flash_mock_t *m)
{
    memset(hal, 0, sizeof(*hal));
    hal->ctx = m;
    hal->flash_read_page = mock_read;
    hal->flash_write_page = mock_write;
    hal->flash_erase_page = mock_erase;
    hal->flash_write_page_at = mock_write_at;
}

static int test_params_layout(void)
{
    am_params_record_t rec;
    am_params_factory_t fac;
    int fails = 0;

    fails += am_test_check(sizeof(am_params_record_t) == 0xE0u,
                           "user record size 0xE0");
    fails += am_test_check(sizeof(am_params_factory_t) == 0x4Cu,
                           "factory record size 0x4C");
    fails += am_test_check(offsetof(am_params_record_t, group) == 0x08u,
                           "group at +0x08");
    fails += am_test_check(offsetof(am_params_record_t, config_word) == 0x09u,
                           "config word at +0x09");
    fails += am_test_check(offsetof(am_params_record_t, channel_scale) == 0x1Cu,
                           "scale at +0x1C");
    fails += am_test_check(offsetof(am_params_record_t, channel_offset) == 0x2Cu,
                           "offset at +0x2C");
    fails += am_test_check(offsetof(am_params_record_t, variance_threshold) ==
                               0x40u,
                           "variance threshold at +0x40");
    fails += am_test_check(offsetof(am_params_record_t, robot_type) == 0x45u,
                           "robot type at +0x45");
    fails += am_test_check(offsetof(am_params_record_t, robot_id) == 0x46u,
                           "robot type at +0x46");
    fails += am_test_check(offsetof(am_params_record_t, armor_state) == 0x47u,
                           "armor state at +0x47");
    fails += am_test_check(offsetof(am_params_record_t, beat_bias) == 0x4Bu,
                           "beat bias at +0x4B");
    fails += am_test_check(offsetof(am_params_record_t, threshold_low) == 0x4Fu,
                           "threshold low at +0x4F");
    fails += am_test_check(offsetof(am_params_record_t, threshold) == 0x53u,
                           "threshold at +0x53");
    fails += am_test_check(offsetof(am_params_record_t, led_config) == 0x57u,
                           "led config at +0x57");
    fails += am_test_check(offsetof(am_params_record_t, attack_params) == 0x87u,
                           "attack params at +0x87");
    fails += am_test_check(offsetof(am_params_record_t, magic3) == 0x9Cu,
                           "magic3 at +0x9C");
    fails += am_test_check(offsetof(am_params_factory_t, uid) == 0x28u,
                           "factory uid at +0x28");
    fails += am_test_check(offsetof(am_params_factory_t, crc16) == 0x42u,
                           "factory crc at +0x42");

    am_params_fill_defaults(&rec, k_uid);
    fails += am_test_check(am_params_validate_record(&rec, k_uid),
                           "defaults validate");
    fails += am_test_check(rec.magic0 == AM_PARAMS_MAGIC0, "magic0");
    fails += am_test_check(rec.magic1 == AM_PARAMS_MAGIC1, "magic1");
    fails += am_test_check(rec.magic2 == AM_PARAMS_MAGIC2, "magic2");
    fails += am_test_check(rec.magic3 == AM_PARAMS_MAGIC3, "magic3");
    fails += am_test_check(rec.group == AM_PARAMS_DEFAULT_GROUP, "group");
    fails += am_test_check(rec.channel_scale[0] == 1.0f, "scale default");
    fails += am_test_check(rec.channel_offset[0] == 0.0f, "offset default");
    fails += am_test_check(rec.variance_threshold > 0.0f,
                           "variance default positive");
    fails += am_test_check(rm_get_le_f32(rec.beat_bias) == 1.9f,
                           "beat bias default 1.9");
    fails += am_test_check(rm_get_le_f32(rec.threshold_low) == 7.0f,
                           "threshold low default 7.0");
    fails += am_test_check(rm_get_le_f32(rec.threshold) == 3.5f,
                           "threshold default 3.5");
    fails += am_test_check(rm_get_le32(rec.attack_params) ==
                               AM_PARAMS_ATTACK_MAGIC,
                           "attack params magic");

    rec.crc16[0] ^= 0x01u;
    fails += am_test_check(!am_params_validate_record(&rec, k_uid),
                           "crc corruption rejected");
    am_params_fill_defaults(&rec, k_uid);
    rec.uid[3] ^= 0x80u;
    fails += am_test_check(!am_params_validate_record(&rec, k_uid),
                           "uid mismatch rejected");
    am_params_fill_defaults(&rec, k_uid);
    rec.group = 16u;
    am_params_record_crc_update(&rec);
    fails += am_test_check(am_params_validate_record(&rec, k_uid),
                           "8-bit group accepted");
    am_params_fill_defaults(&rec, k_uid);
    rec.armor_state[1] = 3u;
    am_params_record_crc_update(&rec);
    fails += am_test_check(!am_params_validate_record(&rec, k_uid),
                           "armor state range rejected");
    am_params_fill_defaults(&rec, k_uid);
    rm_put_le_f32(rec.beat_bias, 0.5f);
    am_params_record_crc_update(&rec);
    fails += am_test_check(!am_params_validate_record(&rec, k_uid),
                           "out-of-range threshold rejected");

    am_params_fill_factory(&fac, k_uid);
    fails += am_test_check(am_params_validate_factory(&fac, k_uid),
                           "factory defaults validate");
    fac.crc16[1] ^= 0x10u;
    fails += am_test_check(!am_params_validate_factory(&fac, k_uid),
                           "factory crc corruption rejected");
    return fails;
}

static int test_params_flash_roundtrip(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_t reloaded;
    int fails = 0;

    mock_init(&mock);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "params init ok");
    fails += am_test_check(params.defaults_applied,
                           "blank flash applies defaults");
    fails += am_test_check(mock.writes == 1u, "defaults written once");
    {
        am_params_record_t stored;
        memcpy(&stored, mock.user, sizeof(stored));
        fails += am_test_check(am_params_validate_record(&stored, k_uid),
                               "flash holds valid default record");
    }

    am_params_set_config_word(&params, 0x12345678u);
    params.record.channel_scale[2] = 2.5f;
    fails += am_test_check(am_params_save(&params) == RM_OK, "params save");
    fails += am_test_check(mock.writes >= 2u, "save increments write count");

    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "params reload ok");
    fails += am_test_check(!reloaded.defaults_applied,
                           "valid record is not replaced");
    fails += am_test_check(am_params_config_word(&reloaded) == 0x12345678u,
                           "config word survives reload");
    fails += am_test_check(reloaded.record.channel_scale[2] == 2.5f,
                           "scale survives reload");
    fails += am_test_check(am_params_brightness(&reloaded) == 0x34u,
                           "brightness byte is config word byte 2");

    /* Corrupt the persistent CRC: next boot must rebuild defaults. */
    mock.user[offsetof(am_params_record_t, crc16)] ^= 0x5Au;
    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "corrupt record init ok");
    fails += am_test_check(reloaded.defaults_applied,
                           "corrupt crc falls back to defaults");
    fails += am_test_check(reloaded.record.channel_scale[2] == 1.0f,
                           "corrupt crc restores default scale");
    {
        am_params_record_t stored;
        memcpy(&stored, mock.user, sizeof(stored));
        fails += am_test_check(am_params_validate_record(&stored, k_uid),
                               "repaired record written back");
    }
    return fails;
}

static int test_params_uid_and_factory(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_factory_t factory;
    uint8_t other_uid[AM_PARAMS_UID_SIZE];
    int fails = 0;

    mock_init(&mock);
    mock_hal(&hal, &mock);
    memcpy(other_uid, k_uid, sizeof(other_uid));
    other_uid[0] ^= 0xFFu;

    /* Valid user record written for k_uid must be rejected for another UID. */
    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "uid record init");
    fails += am_test_check(am_params_save(&params) == RM_OK, "uid record save");
    fails += am_test_check(am_params_init(&params, &hal, other_uid) == RM_OK,
                           "other uid init");
    fails += am_test_check(params.defaults_applied,
                           "uid mismatch rebuilds defaults");

    /* Factory fallback: invalid user page, valid factory payload. */
    mock_init(&mock);
    mock.factory_readable = true;
    am_params_fill_factory(&factory, k_uid);
    memcpy(mock.factory, &factory, sizeof(factory));
    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "factory fallback init");
    fails += am_test_check(params.defaults_applied,
                           "factory fallback applies defaults");
    fails += am_test_check(params.record.group == AM_PARAMS_DEFAULT_GROUP,
                           "factory payload group copied");
    fails += am_test_check(am_params_validate_record(&params.record, k_uid),
                           "factory fallback record valid");
    return fails;
}

AM_TEST_CASE(test_params_layout);
AM_TEST_CASE(test_params_flash_roundtrip);
static int test_params_read_error_preserves(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    int fails = 0;

    mock_init(&mock);
    mock.user_readable = false;
    mock_hal(&hal, &mock);
    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_ERR_IO,
                           "read error propagates");
    fails += am_test_check(mock.writes == 0u, "read error does not write");
    fails += am_test_check(mock.read_errors > 0u, "read error observed");
    return fails;
}

static int test_params_native_page_preserved(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    uint16_t crc;
    int fails = 0;

    mock_init(&mock);
    rm_put_le32(&mock.user[0x00], AM_PARAMS_MAGIC0);
    rm_put_le32(&mock.user[0x04], AM_PARAMS_MAGIC1);
    mock.user[0x08] = 2u;  /* legacy configuration byte */
    mock.user[0x09] = 3u;  /* group */
    mock.user[0x0B] = 0xAAu;
    memcpy(&mock.user[0x28], k_uid, AM_PARAMS_UID_SIZE);
    rm_put_le32(&mock.user[0x44], AM_PARAMS_MAGIC2);
    rm_put_le32(&mock.user[0x48], AM_PARAMS_MAGIC3);
    rm_put_le_f32(&mock.user[0x4B], 2.5f);
    crc = rm_crc16_calc(mock.user, 0x42u, AM_PARAMS_CRC16_SEED);
    rm_put_le16(&mock.user[0x42], crc);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "native page accepted");
    fails += am_test_check(params.native_layout, "native page flagged");
    fails += am_test_check(params.loaded && !params.defaults_applied,
                           "native page not treated as defaults");
    fails += am_test_check(params.record.group == 2u, "native group migrated");
    fails += am_test_check(params.record.config_word[2] == 0xAAu,
                           "native brightness migrated");
    fails += am_test_check(am_params_beat_bias(&params) == 2.5f,
                           "native beat bias migrated");
    fails += am_test_check(mock.writes == 0u, "native page not overwritten");
    params.record.group = 6u;
    params.record.robot_type = 7u;
    params.record.robot_id = 3u;
    fails += am_test_check(am_params_save(&params) == RM_OK,
                           "native page save accepted");
    fails += am_test_check(mock.erases == 3u && mock.write_at_calls == 9u,
                           "native save preserves old, then commits user+backup");
    {
        am_params_t reloaded;

        fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                               "native page reload");
        fails += am_test_check(reloaded.native_layout &&
                                   reloaded.record.group == 6u,
                               "native group persists");
        fails += am_test_check(reloaded.record.robot_type == 7u &&
                                   reloaded.record.robot_id == 3u,
                               "native id/type persist at +45/+46");
        fails += am_test_check(am_params_beat_bias(&reloaded) == 2.5f,
                               "native beat survives group update");
    }
    {
        static const uint8_t word[4] = {0x78u, 0x56u, 0x34u, 0x12u};
        am_params_t word_reloaded;

        memcpy(params.record.config_word, word, sizeof(word));
        fails += am_test_check(am_params_save(&params) == RM_OK,
                               "native config word save");
        fails += am_test_check(
            am_params_init(&word_reloaded, &hal, k_uid) == RM_OK,
            "native config word reload");
        fails += am_test_check(
            rm_get_le32(word_reloaded.record.config_word) == 0x12345678u,
            "native config word round-trips four bytes");
    }
    return fails;
}

/* A failed native save must leave the staged RAM image identical to Flash;
 * rebooting after the failure must still observe the pre-change value. */
static int test_params_native_write_failure(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_t reloaded;
    uint16_t crc;
    int fails = 0;

    mock_init(&mock);
    rm_put_le32(&mock.user[0x00], AM_PARAMS_MAGIC0);
    rm_put_le32(&mock.user[0x04], AM_PARAMS_MAGIC1);
    mock.user[0x08] = 3u; /* group */
    mock.user[0x09] = 2u; /* legacy configuration byte */
    memcpy(&mock.user[0x28], k_uid, AM_PARAMS_UID_SIZE);
    rm_put_le32(&mock.user[0x44], AM_PARAMS_MAGIC2);
    rm_put_le32(&mock.user[0x48], AM_PARAMS_MAGIC3);
    crc = rm_crc16_calc(mock.user, 0x42u, AM_PARAMS_CRC16_SEED);
    rm_put_le16(&mock.user[0x42], crc);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "native failure init");
    fails += am_test_check(params.native_layout &&
                               params.native_raw[0x08] == 3u,
                           "native failure baseline");
    params.record.group = 6u;
    mock.fail_write = true;
    fails += am_test_check(am_params_save(&params) == RM_ERR_IO,
                           "native failed save reports io");
    mock.fail_write = false;
    fails += am_test_check(params.native_raw[0x08] == 3u,
                           "native RAM image unchanged after failure");
    fails += am_test_check(mock.user[0x08] == 3u,
                           "native flash unchanged after failure");

    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "native failure reload");
    fails += am_test_check(reloaded.native_layout &&
                               reloaded.record.group == 3u,
                           "native reboot sees old group");
    return fails;
}

/* If the user-page erase fails, the old committed record (pre-copied to the
 * backup) must survive and be visible after reboot. */
static int test_params_native_backup_recovery(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_t reloaded;
    uint16_t crc;
    int fails = 0;

    mock_init(&mock);
    rm_put_le32(&mock.user[0x00], AM_PARAMS_MAGIC0);
    rm_put_le32(&mock.user[0x04], AM_PARAMS_MAGIC1);
    mock.user[0x08] = 3u;
    mock.user[0x09] = 2u;
    memcpy(&mock.user[0x28], k_uid, AM_PARAMS_UID_SIZE);
    crc = rm_crc16_calc(mock.user, 0x42u, AM_PARAMS_CRC16_SEED);
    rm_put_le16(&mock.user[0x42], crc);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "backup recovery init");
    params.record.group = 6u;
    mock.fail_user_erase = true;
    fails += am_test_check(am_params_save(&params) == RM_ERR_IO,
                           "user erase failure reported");
    mock.fail_user_erase = false;
    fails += am_test_check(mock.user[0x08] == 3u,
                           "user page still holds old record");

    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "backup recovery reload");
    fails += am_test_check(reloaded.native_layout &&
                               reloaded.record.group == 3u,
                           "old committed record survives user failure");
    return fails;
}

/* If the final backup update fails after the user page committed, the new
 * record must win at boot from the user page. */
static int test_params_native_backup_update_failure(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_t reloaded;
    uint16_t crc;
    int fails = 0;

    mock_init(&mock);
    rm_put_le32(&mock.user[0x00], AM_PARAMS_MAGIC0);
    rm_put_le32(&mock.user[0x04], AM_PARAMS_MAGIC1);
    mock.user[0x08] = 3u;
    mock.user[0x09] = 2u;
    memcpy(&mock.user[0x28], k_uid, AM_PARAMS_UID_SIZE);
    crc = rm_crc16_calc(mock.user, 0x42u, AM_PARAMS_CRC16_SEED);
    rm_put_le16(&mock.user[0x42], crc);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "backup update failure init");
    params.record.group = 6u;
    /* pre-copy (3 writes), user commit (3), backup update (3); fail the
     * backup commit word. */
    mock.fail_write_at = 9;
    fails += am_test_check(am_params_save(&params) == RM_OK,
                           "user commit survives backup update failure");
    mock.fail_write_at = 0;
    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "backup update failure reload");
    fails += am_test_check(reloaded.native_layout &&
                               reloaded.record.group == 6u,
                           "new user generation wins after backup failure");
    return fails;
}

AM_TEST_CASE(test_params_uid_and_factory);
AM_TEST_CASE(test_params_read_error_preserves);
AM_TEST_CASE(test_params_native_page_preserved);
AM_TEST_CASE(test_params_native_write_failure);
AM_TEST_CASE(test_params_native_backup_recovery);
AM_TEST_CASE(test_params_native_backup_update_failure);

/* A transient backup read failure must not erase the only committed copy. */
static int test_params_native_backup_read_failure(void)
{
    static flash_mock_t mock;
    am_hal_t hal;
    am_params_t params;
    am_params_t reloaded;
    uint16_t crc;
    int fails = 0;

    mock_init(&mock);
    rm_put_le32(&mock.user[0x00], AM_PARAMS_MAGIC0);
    rm_put_le32(&mock.user[0x04], AM_PARAMS_MAGIC1);
    mock.user[0x08] = 3u;
    mock.user[0x09] = 2u;
    memcpy(&mock.user[0x28], k_uid, AM_PARAMS_UID_SIZE);
    crc = rm_crc16_calc(mock.user, 0x42u, AM_PARAMS_CRC16_SEED);
    rm_put_le16(&mock.user[0x42], crc);
    mock_hal(&hal, &mock);

    fails += am_test_check(am_params_init(&params, &hal, k_uid) == RM_OK,
                           "backup read failure init");
    params.record.group = 6u;
    fails += am_test_check(am_params_save(&params) == RM_OK,
                           "backup read failure seed save");
    mock.backup_readable = false;
    params.record.group = 7u;
    fails += am_test_check(am_params_save(&params) == RM_ERR_IO,
                           "backup read failure reported");
    mock.backup_readable = true;
    fails += am_test_check(am_params_init(&reloaded, &hal, k_uid) == RM_OK,
                           "backup read failure reload");
    fails += am_test_check(reloaded.native_layout &&
                               reloaded.record.group == 6u,
                           "backup read failure keeps committed value");
    return fails;
}

AM_TEST_CASE(test_params_native_backup_read_failure);
