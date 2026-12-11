#ifndef AM_PARAMS_H
#define AM_PARAMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM persistent parameter model.
 *
 * External contract (docs/ARCHITECTURE.md 2.2, reports/AM_report.md 8.1):
 *   - factory page 0x0801E000, record size 0x4C (76 bytes)
 *   - user page    0x0801F800, record size 0xE0 (224 bytes)
 *   - bootloader hand-off block at 0x08004800, 0x2C bytes, magic at +0x28
 *
 * The user record is the runtime configuration block.  Its field offsets
 * follow the decompiled config pointer (0x20002E0C) exactly for every field
 * that the original firmware touches:
 *
 *   0x00  magic0    0x12345678          (factory record only in the original;
 *                                        mirrored here as user magic)
 *   0x04  magic1    0x23336666
 *   0x08  u8  group                    dynamic CAN address base (0x240+group)
 *   0x09  u8  config_word[4]           0x05/0x06 command word (LE)
 *   0x0D  u8  uid[12]                  device UID copy (original factory +0x28)
 *   0x19  u8  crc16[2]                 CRC16 over the record, skip these bytes
 *   0x1C  f32 channel_scale[4]
 *   0x2C  f32 channel_offset[4]
 *   0x3C  magic2    0x95111200
 *   0x40  f32 variance_threshold
 *   0x45  u8  robot_type
 *   0x46  u8  robot_id
 *   0x47  u8  armor_state[4]           persisted hit counters (0..2)
 *   0x4B  f32 beat_bias
 *   0x4F  f32 threshold_low
 *   0x53  f32 threshold
 *   0x57  u8  led_config[0x30]
 *   0x87  u8  attack_params[0x15]
 *   0x9C  magic3    0x97090100
 *
 * The UID copy, CRC and the magic2/magic3 slots live in the reserved gaps of
 * the original user record, so all decision-relevant offsets are unchanged.
 * The original validated magic/UID/CRC on the factory record; this module
 * applies the same scheme to the user record and keeps factory validation for
 * the fallback path.  See the AM report for the field evidence; the exact
 * CRC coverage is an inferred extension.
 *
 * Defaults that are confirmed from the image:
 *   beat_bias = 1.9f (0x3FF33333), threshold_low = 7.0f (0x40E00000),
 *   threshold = 3.5f (0x40600000), armor module type 2.
 * The variance threshold default (1000.0f) and scale/offset defaults
 * (1.0f / 0.0f) are [INFERRED].
 */

#define AM_PARAMS_USER_SIZE 0xE0u
#define AM_PARAMS_FACTORY_SIZE 0x4Cu
#define AM_PARAMS_BOOT_META_SIZE 0x2Cu
#define AM_PARAMS_UID_SIZE 12u

#define AM_PARAMS_MAGIC0 0x12345678u
#define AM_PARAMS_MAGIC1 0x23336666u
#define AM_PARAMS_MAGIC2 0x95111200u
#define AM_PARAMS_MAGIC3 0x97090100u
#define AM_PARAMS_BOOT_MAGIC 0x97090100u
#define AM_PARAMS_ATTACK_MAGIC 0x5DFF09E4u
#define AM_PARAMS_CRC16_SEED 0x1862u

#define AM_PARAMS_DEFAULT_GROUP 2u
#define AM_PARAMS_DEFAULT_BRIGHTNESS 0xFFu
#define AM_PARAMS_DEFAULT_VARIANCE_THRESHOLD 1000.0f
#define AM_PARAMS_DEFAULT_BEAT_BIAS 1.9f
#define AM_PARAMS_DEFAULT_THRESHOLD_LOW 7.0f
#define AM_PARAMS_DEFAULT_THRESHOLD 3.5f

typedef struct am_params_record {
    uint32_t magic0;                /* 0x00 */
    uint32_t magic1;                /* 0x04 */
    uint8_t group;                  /* 0x08 */
    uint8_t config_word[4];         /* 0x09 */
    uint8_t uid[AM_PARAMS_UID_SIZE];/* 0x0D */
    uint8_t crc16[2];               /* 0x19 */
    uint8_t reserved0;              /* 0x1B */
    float channel_scale[4];         /* 0x1C */
    float channel_offset[4];        /* 0x2C */
    uint32_t magic2;                /* 0x3C */
    float variance_threshold;       /* 0x40 */
    uint8_t reserved1;              /* 0x44 */
    uint8_t robot_type;              /* 0x45 */
    uint8_t robot_id;                /* 0x46 */
    uint8_t armor_state[4];         /* 0x47 */
    uint8_t beat_bias[4];           /* 0x4B */
    uint8_t threshold_low[4];       /* 0x4F */
    uint8_t threshold[4];           /* 0x53 */
    uint8_t led_config[0x30];       /* 0x57 */
    uint8_t attack_params[0x15];    /* 0x87 */
    uint32_t magic3;                /* 0x9C */
    uint8_t reserved2[0x40];        /* 0xA0 */
} am_params_record_t;

typedef struct am_params_factory {
    uint32_t magic0;                /* 0x00 */
    uint32_t magic1;                /* 0x04 */
    uint8_t defaults[0x20];         /* 0x08 */
    uint8_t uid[AM_PARAMS_UID_SIZE];/* 0x28 */
    uint8_t reserved0[0x0E];        /* 0x34 */
    uint8_t crc16[2];               /* 0x42 */
    uint32_t magic2;                /* 0x44 */
    uint32_t magic3;                /* 0x48 */
} am_params_factory_t;

RM_STATIC_ASSERT(sizeof(am_params_record_t) == AM_PARAMS_USER_SIZE,
                 "am user record must be 0xE0 bytes");
RM_STATIC_ASSERT(offsetof(am_params_record_t, magic0) == 0x00u,
                 "user magic0 offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, group) == 0x08u,
                 "user group offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, config_word) == 0x09u,
                 "user config word offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, uid) == 0x0Du,
                 "user uid offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, crc16) == 0x19u,
                 "user crc offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, channel_scale) == 0x1Cu,
                 "user scale offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, channel_offset) == 0x2Cu,
                 "user offset base");
RM_STATIC_ASSERT(offsetof(am_params_record_t, magic2) == 0x3Cu,
                 "user magic2 offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, variance_threshold) == 0x40u,
                 "user variance offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, robot_type) == 0x45u,
                 "user robot type offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, robot_id) == 0x46u,
                 "user robot id offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, armor_state) == 0x47u,
                 "user armor state offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, beat_bias) == 0x4Bu,
                 "user beat bias offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, threshold_low) == 0x4Fu,
                 "user threshold low offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, threshold) == 0x53u,
                 "user threshold offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, led_config) == 0x57u,
                 "user led config offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, attack_params) == 0x87u,
                 "user attack params offset");
RM_STATIC_ASSERT(offsetof(am_params_record_t, magic3) == 0x9Cu,
                 "user magic3 offset");

RM_STATIC_ASSERT(sizeof(am_params_factory_t) == AM_PARAMS_FACTORY_SIZE,
                 "am factory record must be 0x4C bytes");
RM_STATIC_ASSERT(offsetof(am_params_factory_t, uid) == 0x28u,
                 "factory uid offset");
RM_STATIC_ASSERT(offsetof(am_params_factory_t, crc16) == 0x42u,
                 "factory crc offset");
RM_STATIC_ASSERT(offsetof(am_params_factory_t, magic2) == 0x44u,
                 "factory magic2 offset");
RM_STATIC_ASSERT(offsetof(am_params_factory_t, magic3) == 0x48u,
                 "factory magic3 offset");

typedef struct am_params {
    const am_hal_t *hal;
    am_params_record_t record;
    uint8_t native_raw[AM_PARAMS_USER_SIZE];
    uint8_t device_uid[AM_PARAMS_UID_SIZE];
    bool has_uid;
    bool loaded;
    bool defaults_applied;
    /* A page validated in the original 0x28-UID / 0x42-CRC layout.  It is kept
     * read-only so a temporary format mismatch cannot overwrite user data. */
    bool native_layout;
} am_params_t;

/* Initialise from the user page, falling back to defaults (and writing the
 * repaired record back) when the record is absent or corrupt. */
rm_err_t am_params_init(am_params_t *p, const am_hal_t *hal,
                        const uint8_t uid[AM_PARAMS_UID_SIZE]);

rm_err_t am_params_load(am_params_t *p);
rm_err_t am_params_save(am_params_t *p);

/* Whole-record checks (magic, UID, CRC, structural ranges). */
bool am_params_validate_record(const am_params_record_t *rec,
                               const uint8_t uid[AM_PARAMS_UID_SIZE]);
bool am_params_validate_factory(const am_params_factory_t *fac,
                                const uint8_t uid[AM_PARAMS_UID_SIZE]);

/* Fill a record/factory page with factory defaults for the given UID. */
void am_params_fill_defaults(am_params_record_t *rec,
                             const uint8_t uid[AM_PARAMS_UID_SIZE]);
void am_params_fill_factory(am_params_factory_t *fac,
                            const uint8_t uid[AM_PARAMS_UID_SIZE]);

uint16_t am_params_record_crc(const am_params_record_t *rec);
uint16_t am_params_factory_crc(const am_params_factory_t *fac);
void am_params_record_crc_update(am_params_record_t *rec);

/* Typed accessors (store/load little-endian on the byte-array fields). */
float am_params_channel_scale(const am_params_t *p, uint8_t ch);
float am_params_channel_offset(const am_params_t *p, uint8_t ch);
float am_params_variance_threshold(const am_params_t *p);
float am_params_beat_bias(const am_params_t *p);
float am_params_threshold_low(const am_params_t *p);
float am_params_threshold(const am_params_t *p);
void am_params_set_beat_bias(am_params_t *p, float v);
void am_params_set_threshold_low(am_params_t *p, float v);
void am_params_set_threshold(am_params_t *p, float v);
uint8_t am_params_armor_state(const am_params_t *p, uint8_t ch);
void am_params_set_armor_state(am_params_t *p, uint8_t ch, uint8_t state);
uint8_t am_params_brightness(const am_params_t *p);
uint32_t am_params_config_word(const am_params_t *p);
void am_params_set_config_word(am_params_t *p, uint32_t word);

#ifdef __cplusplus
}
#endif

#endif /* AM_PARAMS_H */
