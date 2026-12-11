#include "fi/fi_descriptor.h"

#include <string.h>

#include "rm/core/endian.h"
#include "rm/proto/protocol_constants.h"

/* Spare bytes in the same page hold a commit marker and a duplicate of the
 * primary 0x1F-byte image.  A page whose two copies disagree (for example one
 * data byte erased by a failed erase) is not published.  Legacy pages without
 * the marker remain readable. */
#define FI_DESC_COMMIT_OFF 0x33u
#define FI_DESC_COMMIT2_OFF 0x56u
#define FI_DESC_COMMIT3_OFF 0x80u
#define FI_DESC_COMMIT4_OFF 0xB0u
#define FI_DESC_COMMIT_MAGIC 0x31434946u /* "FIC1" little endian */
#define FI_DESC_COMMIT_LEN (4u + FI_DESC_READ_LEN)
#define FI_DESC_ERASED_BYTE 0xFFu /* erased NOR flash reads as all ones */
RM_STATIC_ASSERT((FI_DESC_COMMIT_OFF + FI_DESC_COMMIT_LEN) <=
                     FI_DESC_COMMIT2_OFF,
                 "descriptor commit areas do not overlap");
RM_STATIC_ASSERT((FI_DESC_COMMIT2_OFF + FI_DESC_COMMIT_LEN) <=
                     FI_DESC_WRITE_LEN,
                 "second descriptor commit area fits");
RM_STATIC_ASSERT((FI_DESC_COMMIT3_OFF + FI_DESC_COMMIT_LEN) <=
                     FI_DESC_COMMIT4_OFF,
                 "third/fourth commit areas do not overlap");
RM_STATIC_ASSERT((FI_DESC_COMMIT4_OFF + FI_DESC_COMMIT_LEN) <=
                     FI_DESC_FORMAT_OFF,
                 "format tag follows the commit copies");

RM_STATIC_ASSERT((FI_DESC_BLOCK_OFF + FI_DESC_BLOCK_LEN) <= FI_DESC_TOTAL_LEN,
                 "descriptor block fits");
RM_STATIC_ASSERT((FI_DESC_BACKUP_OFF + 8u) == FI_DESC_UID_OFF,
                 "backup/uid adjacency");
RM_STATIC_ASSERT((FI_DESC_UID_OFF + FI_DESC_UID_LEN) <= FI_DESC_TOTAL_LEN,
                 "device uid fits");
RM_STATIC_ASSERT(FI_DESC_WRITE_LEN >= FI_DESC_READ_LEN,
                 "write covers startup read");

static bool raw_magic_valid(const uint8_t *raw)
{
    return rm_get_le32(raw + FI_DESC_BLOCK_OFF) == FI_DESC_MAGIC;
}

/* Reference default block at 0x08007838: magic, +4 = 1, all other zero. */
static void restore_default_block(uint8_t *raw)
{
    memset(raw + FI_DESC_BLOCK_OFF, 0, FI_DESC_BLOCK_LEN);
    rm_put_le32(raw + FI_DESC_BLOCK_OFF, FI_DESC_MAGIC);
    raw[FI_DESC_STATUS_OFF] = 1u;
}

/* A page without a committed magic word is not trusted at all: partial
 * programming must not publish a mix of old and new fields. */
static void reset_image(uint8_t *raw)
{
    memset(raw, 0, FI_DESC_TOTAL_LEN);
    raw[FI_DESC_REPORT_FLAGS_OFF] = 2u;
    restore_default_block(raw);
}

static void sanitize(fi_descriptor_t *desc)
{
    if (desc->raw[FI_DESC_FIELD_OFF] > FI_DESC_FIELD_MAX) {
        desc->raw[FI_DESC_FIELD_OFF] = 0u;
    }
}

void fi_descriptor_init(fi_descriptor_t *desc, const fi_hal_t *hal)
{
    if (desc == NULL) {
        return;
    }
    memset(desc, 0, sizeof(*desc));
    desc->hal = hal;
    desc->available = true;
    desc->raw[FI_DESC_REPORT_FLAGS_OFF] = 2u; /* XTEA-CBC on a fresh image */
    restore_default_block(desc->raw);
    /* Runtime request descriptor initial value: 01 00 00 02 01. */
    desc->request[0] = 1u;
    desc->request[3] = 2u;
    desc->request[4] = 1u;
}

rm_err_t fi_descriptor_load(fi_descriptor_t *desc)
{
    rm_err_t first = RM_OK;
    rm_err_t err;
    uint32_t cfg0;
    uint32_t cfg1;
    uint8_t commit[FI_DESC_COMMIT_LEN];
    uint8_t commit2[FI_DESC_COMMIT_LEN];
    uint8_t commit3[FI_DESC_COMMIT_LEN];
    uint8_t commit4[FI_DESC_COMMIT_LEN];
    uint8_t format[4];
    bool corrupt;
    bool tagged;
    bool any_commit;
    bool need_save = false;

    if (desc == NULL) {
        return RM_ERR_PARAM;
    }
    desc->available = false;

    memset(desc->raw, 0, sizeof(desc->raw));
    memset(desc->cfg, 0, sizeof(desc->cfg));

    err = fi_hal_flash_read(desc->hal, FI_DESC_FLASH_ADDR, desc->raw,
                            FI_DESC_READ_LEN);
    if (err != RM_OK) {
        /* A transient read failure must not erase/rewrite the descriptor. */
        return err;
    }

    err = fi_hal_flash_read(desc->hal, FI_DESC_CFG_ADDR, desc->cfg,
                            FI_CFG_LEN);
    if (err != RM_OK) {
        return err;
    }

    err = fi_hal_flash_read(desc->hal,
                            FI_DESC_FLASH_ADDR + FI_DESC_COMMIT_OFF, commit,
                            sizeof(commit));
    if (err != RM_OK) {
        return err;
    }
    err = fi_hal_flash_read(desc->hal,
                            FI_DESC_FLASH_ADDR + FI_DESC_COMMIT2_OFF, commit2,
                            sizeof(commit2));
    if (err != RM_OK) {
        return err;
    }
    err = fi_hal_flash_read(desc->hal,
                            FI_DESC_FLASH_ADDR + FI_DESC_COMMIT3_OFF, commit3,
                            sizeof(commit3));
    if (err != RM_OK) {
        return err;
    }
    err = fi_hal_flash_read(desc->hal,
                            FI_DESC_FLASH_ADDR + FI_DESC_COMMIT4_OFF, commit4,
                            sizeof(commit4));
    if (err != RM_OK) {
        return err;
    }
    err = fi_hal_flash_read(desc->hal,
                            FI_DESC_FLASH_ADDR + FI_DESC_FORMAT_OFF, format,
                            sizeof(format));
    if (err != RM_OK) {
        return err;
    }

    tagged = (rm_get_le32(format) == FI_DESC_FORMAT_MAGIC);
    any_commit = false;
    corrupt = !raw_magic_valid(desc->raw);
    if (!corrupt) {
        /* Any present commit copy that disagrees with the primary image
         * means one copy lost a byte (for example an interrupted erase); do
         * not publish a mix.  Multiple independent copies prevent erasing
         * one marker from hiding the damage. */
        if (rm_get_le32(commit) == FI_DESC_COMMIT_MAGIC) {
            any_commit = true;
            if (memcmp(&commit[4], desc->raw, FI_DESC_READ_LEN) != 0) {
                corrupt = true;
            }
        }
        if (rm_get_le32(commit2) == FI_DESC_COMMIT_MAGIC) {
            any_commit = true;
            if (memcmp(&commit2[4], desc->raw, FI_DESC_READ_LEN) != 0) {
                corrupt = true;
            }
        }
        if (rm_get_le32(commit3) == FI_DESC_COMMIT_MAGIC) {
            any_commit = true;
            if (memcmp(&commit3[4], desc->raw, FI_DESC_READ_LEN) != 0) {
                corrupt = true;
            }
        }
        if (rm_get_le32(commit4) == FI_DESC_COMMIT_MAGIC) {
            any_commit = true;
            if (memcmp(&commit4[4], desc->raw, FI_DESC_READ_LEN) != 0) {
                corrupt = true;
            }
        }
        /* A page written by this firmware carries the format tag.  If every
         * commit copy vanished while the last-written magic survived, the
         * page is a partial erase, not a legacy image: reject it. */
        if (tagged && !any_commit) {
            corrupt = true;
        }
    }
    if (corrupt) {
        /* Blank, half-written or inconsistent page: discard every partial
         * field instead of combining them with the config mirror. */
        memset(desc->raw, 0, sizeof(desc->raw));
        desc->raw[FI_DESC_REPORT_FLAGS_OFF] = 2u;
    }
    sanitize(desc);

    cfg0 = rm_get_le32(desc->cfg);
    cfg1 = rm_get_le32(desc->cfg + 4u);
    if ((rm_get_le32(desc->raw) != cfg0) ||
        (rm_get_le32(desc->raw + 4u) != cfg1)) {
        rm_put_le32(desc->raw, cfg0);
        rm_put_le32(desc->raw + 4u, cfg1);
        need_save = true;
    }

    if (!raw_magic_valid(desc->raw)) {
        restore_default_block(desc->raw);
        need_save = true;
    }

    /* Reference 080074CC fills backups from config and UID from 0x1FFFF7AC. */
    rm_put_le32(desc->raw + FI_DESC_BACKUP_OFF, cfg0);
    rm_put_le32(desc->raw + FI_DESC_BACKUP_OFF + 4u, cfg1);
    err = fi_hal_flash_read(desc->hal, FI_DESC_DEVICE_UID_ADDR,
                            desc->raw + FI_DESC_UID_OFF, FI_DESC_UID_LEN);
    if (err != RM_OK) {
        return err;
    }

    desc->loaded = true;
    desc->available = true;

    if (need_save) {
        err = fi_descriptor_save(desc);
        if ((err != RM_OK) && (first == RM_OK)) {
            first = err;
        }
    }
    return first;
}

rm_err_t fi_descriptor_save(fi_descriptor_t *desc)
{
    rm_err_t err;
    uint32_t state;
    uint8_t image[FI_DESC_WRITE_LEN];
    /* One pad byte keeps the F0 halfword programmer from reading past the
     * buffer; the extra byte is written but never interpreted. */
    uint8_t commit3[FI_DESC_COMMIT_LEN + 1u];
    uint8_t commit4[FI_DESC_COMMIT_LEN + 1u];
    uint8_t format[4];
    uint8_t magic[4];

    if (desc == NULL) {
        return RM_ERR_PARAM;
    }
    if (!desc->available) {
        return RM_ERR_STATE;
    }

    /* Program every byte except the magic word first and commit the magic
     * last.  A power loss before the commit leaves an invalid page (and the
     * loader discards it) rather than a half-valid mix of old/new fields. */
    memcpy(image, desc->raw, sizeof(image));
    rm_put_le32(image + FI_DESC_BLOCK_OFF, 0u);
    rm_put_le32(magic, FI_DESC_MAGIC);
    /* The duplicate keeps the committed magic value, not the zeroed staging
     * placeholder, so it matches the final page byte for byte. */
    memcpy(&image[FI_DESC_COMMIT_OFF + 4u], desc->raw, FI_DESC_READ_LEN);
    rm_put_le32(&image[FI_DESC_COMMIT_OFF], FI_DESC_COMMIT_MAGIC);
    memcpy(&image[FI_DESC_COMMIT2_OFF + 4u], desc->raw, FI_DESC_READ_LEN);
    rm_put_le32(&image[FI_DESC_COMMIT2_OFF], FI_DESC_COMMIT_MAGIC);
    memcpy(&commit3[4], desc->raw, FI_DESC_READ_LEN);
    rm_put_le32(commit3, FI_DESC_COMMIT_MAGIC);
    commit3[FI_DESC_COMMIT_LEN] = FI_DESC_ERASED_BYTE;
    memcpy(&commit4[4], desc->raw, FI_DESC_READ_LEN);
    rm_put_le32(commit4, FI_DESC_COMMIT_MAGIC);
    commit4[FI_DESC_COMMIT_LEN] = FI_DESC_ERASED_BYTE;
    rm_put_le32(format, FI_DESC_FORMAT_MAGIC);

    state = fi_hal_irq_save(desc->hal);
    err = fi_hal_flash_erase_page(desc->hal, FI_DESC_FLASH_ADDR);
    if (err == RM_OK) {
        err = fi_hal_flash_write(desc->hal, FI_DESC_FLASH_ADDR, image,
                                 FI_DESC_BLOCK_OFF);
    }
    if (err == RM_OK) {
        err = fi_hal_flash_write(
            desc->hal, FI_DESC_FLASH_ADDR + FI_DESC_BLOCK_OFF + 4u,
            &image[FI_DESC_BLOCK_OFF + 4u],
            FI_DESC_WRITE_LEN - FI_DESC_BLOCK_OFF - 4u);
    }
    if (err == RM_OK) {
        err = fi_hal_flash_write(desc->hal,
                                 FI_DESC_FLASH_ADDR + FI_DESC_COMMIT3_OFF,
                                 commit3, sizeof(commit3));
    }
    if (err == RM_OK) {
        err = fi_hal_flash_write(desc->hal,
                                 FI_DESC_FLASH_ADDR + FI_DESC_COMMIT4_OFF,
                                 commit4, sizeof(commit4));
    }
    if (err == RM_OK) {
        err = fi_hal_flash_write(desc->hal,
                                 FI_DESC_FLASH_ADDR + FI_DESC_FORMAT_OFF,
                                 format, sizeof(format));
    }
    if (err == RM_OK) {
        err = fi_hal_flash_write(desc->hal,
                                 FI_DESC_FLASH_ADDR + FI_DESC_BLOCK_OFF,
                                 magic, sizeof(magic));
    }
    fi_hal_irq_restore(desc->hal, state);
    return err;
}

bool fi_descriptor_magic_valid(const fi_descriptor_t *desc)
{
    if (desc == NULL) {
        return false;
    }
    return raw_magic_valid(desc->raw);
}

uint8_t fi_descriptor_mode(const fi_descriptor_t *desc)
{
    if (desc == NULL) {
        return 0u;
    }
    return desc->raw[FI_DESC_MODE_OFF];
}

rm_err_t fi_descriptor_set_mode(fi_descriptor_t *desc, uint8_t mode)
{
    if (desc == NULL) {
        return RM_ERR_PARAM;
    }
    if ((mode != 1u) && (mode != 2u)) {
        return RM_ERR_PARAM;
    }
    desc->raw[FI_DESC_MODE_OFF] = mode;
    return RM_OK;
}

rm_err_t fi_descriptor_set_block(fi_descriptor_t *desc,
                                 const uint8_t block[FI_DESC_BLOCK_LEN])
{
    if ((desc == NULL) || (block == NULL)) {
        return RM_ERR_PARAM;
    }
    /* 0x31 validates the magic carried in the first four payload bytes. */
    if (rm_get_le32(block) != FI_DESC_MAGIC) {
        return RM_ERR_PARAM;
    }
    memcpy(desc->raw + FI_DESC_BLOCK_OFF, block, FI_DESC_BLOCK_LEN);
    return RM_OK;
}

const uint8_t *fi_descriptor_block(const fi_descriptor_t *desc)
{
    if (desc == NULL) {
        return NULL;
    }
    return desc->raw + FI_DESC_BLOCK_OFF;
}

rm_err_t fi_descriptor_get_block(fi_descriptor_t *desc,
                                 uint8_t out[FI_DESC_BLOCK_LEN])
{
    bool repaired = false;

    if ((desc == NULL) || (out == NULL)) {
        return RM_ERR_PARAM;
    }
    if (!raw_magic_valid(desc->raw)) {
        reset_image(desc->raw);
        repaired = true;
    }
    memcpy(out, desc->raw + FI_DESC_BLOCK_OFF, FI_DESC_BLOCK_LEN);
    if (repaired) {
        return fi_descriptor_save(desc);
    }
    return RM_OK;
}

rm_err_t fi_descriptor_get_info(const fi_descriptor_t *desc,
                                uint8_t out[FI_DESC_INFO_LEN])
{
    if ((desc == NULL) || (out == NULL)) {
        return RM_ERR_PARAM;
    }
    memcpy(out, desc->raw + FI_DESC_BACKUP_OFF, 8u);
    memcpy(out + 8u, desc->raw + FI_DESC_UID_OFF, FI_DESC_UID_LEN);
    rm_put_le32(out + 20u, 0u);
    return RM_OK;
}

rm_err_t fi_descriptor_set_request(fi_descriptor_t *desc, uint8_t block,
                                   uint8_t half, uint8_t sender_type,
                                   uint8_t sender_id)
{
    if (desc == NULL) {
        return RM_ERR_PARAM;
    }
    /* The reference clears the write flag and raises the read marker before
     * validating the selectors, so an out-of-range request still exits write
     * mode while the previous valid routing fields remain. */
    fi_descriptor_set_pending(desc, false, true);
    if ((block >= 3u) || (half >= 2u)) {
        return RM_ERR_PARAM;
    }

    desc->request[FI_DESC_REQ_SENDER_TYPE_OFF] = sender_type;
    desc->request[FI_DESC_REQ_SENDER_HI_OFF] =
        (uint8_t)(sender_id >> RM_ADDR_HI_SHIFT);
    desc->request[FI_DESC_REQ_SENDER_LO_OFF] =
        (uint8_t)(sender_id & RM_ADDR_ID_MASK);
    desc->request[FI_DESC_REQ_BLOCK_OFF] = block;
    desc->request[FI_DESC_REQ_HALF_OFF] = half;
    return RM_OK;
}

void fi_descriptor_set_pending(fi_descriptor_t *desc, bool write_pending,
                               bool read_pending)
{
    if (desc == NULL) {
        return;
    }
    /* Reference layout: +5 is the 0x1606 read marker, +6 the 0x1605 write
     * flag checked by the 10 ms card transaction. */
    desc->request[FI_DESC_REQ_READ_FLAG_OFF] = read_pending ? 1u : 0u;
    desc->request[FI_DESC_REQ_WRITE_FLAG_OFF] = write_pending ? 1u : 0u;
}

void fi_descriptor_set_device_uid(fi_descriptor_t *desc,
                                  const uint8_t uid[FI_DESC_UID_LEN])
{
    if ((desc == NULL) || (uid == NULL)) {
        return;
    }
    memcpy(desc->raw + FI_DESC_UID_OFF, uid, FI_DESC_UID_LEN);
}
