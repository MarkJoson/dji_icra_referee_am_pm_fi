#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_descriptor.h"
#include "rm/core/endian.h"

#define FAKE_PAGE_SIZE 0x400u
#define FAKE_UID_SIZE 16u

typedef struct {
    fi_hal_t hal;
    uint8_t page[FAKE_PAGE_SIZE];
    uint8_t cfg[FI_CFG_LEN];
    uint8_t uid[FAKE_UID_SIZE];
    unsigned erase_count;
    unsigned write_count;
    unsigned read_count;
    size_t total_written;
    unsigned fail_write_number; /* 1-based; 0 disables */
} fake_flash_t;

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

static rm_err_t fake_read(void *ctx, uint32_t addr, void *dst, size_t len)
{
    fake_flash_t *f = (fake_flash_t *)ctx;

    f->read_count++;
    if ((addr >= FI_DESC_FLASH_ADDR) &&
        ((addr - FI_DESC_FLASH_ADDR) + len <= FAKE_PAGE_SIZE)) {
        memcpy(dst, &f->page[addr - FI_DESC_FLASH_ADDR], len);
        return RM_OK;
    }
    if (addr == FI_DESC_CFG_ADDR) {
        if (len > sizeof(f->cfg)) {
            return RM_ERR_LEN;
        }
        memcpy(dst, f->cfg, len);
        return RM_OK;
    }
    if (addr == FI_DESC_DEVICE_UID_ADDR) {
        if (len > sizeof(f->uid)) {
            return RM_ERR_LEN;
        }
        memcpy(dst, f->uid, len);
        return RM_OK;
    }
    return RM_ERR_PARAM;
}

static rm_err_t fake_write(void *ctx, uint32_t addr, const void *src,
                           size_t len)
{
    fake_flash_t *f = (fake_flash_t *)ctx;
    const uint8_t *bytes = (const uint8_t *)src;
    uint32_t off;
    size_t i;

    if ((addr < FI_DESC_FLASH_ADDR) ||
        ((addr - FI_DESC_FLASH_ADDR) + len > FAKE_PAGE_SIZE)) {
        return RM_ERR_PARAM;
    }
    f->write_count++;
    if ((f->fail_write_number != 0u) &&
        (f->write_count == f->fail_write_number)) {
        return RM_ERR_IO;
    }
    off = addr - FI_DESC_FLASH_ADDR;
    /* NOR programming can only clear bits. */
    for (i = 0u; i < len; ++i) {
        f->page[off + i] &= bytes[i];
    }
    f->total_written += len;
    return RM_OK;
}

static rm_err_t fake_erase(void *ctx, uint32_t addr)
{
    fake_flash_t *f = (fake_flash_t *)ctx;

    if (addr != FI_DESC_FLASH_ADDR) {
        return RM_ERR_PARAM;
    }
    memset(f->page, 0xFF, sizeof(f->page));
    f->erase_count++;
    return RM_OK;
}

static void fake_init(fake_flash_t *f)
{
    memset(f, 0, sizeof(*f));
    memset(f->page, 0xFF, sizeof(f->page));
    memset(f->uid, 0x3C, sizeof(f->uid));
    f->hal.ctx = f;
    f->hal.flash_read = fake_read;
    f->hal.flash_write = fake_write;
    f->hal.flash_erase_page = fake_erase;
}

static void make_block(uint8_t block[FI_DESC_BLOCK_LEN], uint8_t marker)
{
    memset(block, 0, FI_DESC_BLOCK_LEN);
    rm_put_le32(block, FI_DESC_MAGIC);
    block[4] = 1u; /* status */
    block[5] = marker;
}

static void test_save_load_roundtrip(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    fi_descriptor_t reloaded;
    uint8_t block[FI_DESC_BLOCK_LEN];
    uint8_t info[FI_DESC_INFO_LEN];
    static const uint8_t dev_uid[FI_DESC_UID_LEN] = {
        0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u,
        0x77u, 0x88u, 0x99u, 0xAAu, 0xBBu, 0xCCu};

    fake_init(&f);
    memcpy(f.uid, dev_uid, sizeof(dev_uid));
    f.cfg[0] = 0x10u;
    f.cfg[1] = 0x20u;
    f.cfg[2] = 0x30u;
    f.cfg[3] = 0x40u;

    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_magic_valid(&desc), "init magic");
    check(desc.raw[FI_DESC_STATUS_OFF] == 1u, "init status");

    check(fi_descriptor_set_mode(&desc, 2u) == RM_OK, "set mode 2");
    make_block(block, 0x5Au);
    check(fi_descriptor_set_block(&desc, block) == RM_OK, "set block");
    fi_descriptor_set_device_uid(&desc, dev_uid);
    check(fi_descriptor_save(&desc) == RM_OK, "save");
    check(f.total_written == FI_DESC_WRITE_LEN + 0x48u + 4u,
          "writes 0x1F words + padded commits + format tag");
    check(f.write_count == 6u, "magic committed last");
    check(memcmp(&f.page[FI_DESC_BLOCK_OFF],
                 &(const uint8_t[4]){0xE4u, 0x09u, 0xFFu, 0x5Du}, 4u) == 0,
          "magic word in page");
    check(f.erase_count == 1u, "one page erase");

    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "reload");
    check(fi_descriptor_magic_valid(&reloaded), "magic after reload");
    check(fi_descriptor_mode(&reloaded) == 2u, "mode after reload");
    check(fi_descriptor_block(&reloaded)[5] == 0x5Au, "block after reload");
    check(memcmp(&reloaded.raw[0x00], &f.cfg[0], 4u) == 0,
          "config mirror 0 merged");
    check(memcmp(&reloaded.raw[0x04], &f.cfg[4], 4u) == 0,
          "config mirror 1 merged");
    check(fi_descriptor_get_info(&reloaded, info) == RM_OK, "info");
    check(memcmp(&info[8], dev_uid, FI_DESC_UID_LEN) == 0,
          "info device uid");
    check(rm_get_le32(&info[20]) == 0u, "info trailing zero");

    /* A single erased data byte with the old magic still present must not be
     * published: the duplicate copy no longer matches. */
    f.page[0x0Fu] = 0xFFu;
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "corrupt reload repairs");
    check(fi_descriptor_mode(&reloaded) == 0u, "corrupt page mode default");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "corrupt page block default");
    check(fi_descriptor_magic_valid(&reloaded), "corrupt repaired magic");

    /* Erasing the first commit marker together with a data byte must not
     * turn the page into an accepted "legacy" page: the second copy still
     * detects the mismatch. */
    f.page[0x0Fu] = 0xFFu;          /* data byte erased */
    memset(&f.page[0x33u], 0xFF, 4u); /* first commit marker erased */
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "marker1 loss reload");
    check(fi_descriptor_mode(&reloaded) == 0u,
          "marker1 loss mode default");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "marker1 loss block default");

    /* Even losing both in-page markers plus a data byte leaves the third
     * copy as an independent check. */
    f.page[0x0Fu] = 0xFFu;
    memset(&f.page[0x33u], 0xFF, 4u);
    memset(&f.page[0x56u], 0xFF, 4u);
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "marker1+2 loss reload");
    check(fi_descriptor_mode(&reloaded) == 0u,
          "marker1+2 loss mode default");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "marker1+2 loss block default");

    /* Losing three in-page markers still leaves the fourth copy. */
    f.page[0x0Fu] = 0xFFu;
    memset(&f.page[0x33u], 0xFF, 4u);
    memset(&f.page[0x56u], 0xFF, 4u);
    memset(&f.page[0x80u], 0xFF, 4u);
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "marker1+2+3 loss reload");
    check(fi_descriptor_mode(&reloaded) == 0u,
          "marker1+2+3 loss mode default");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "marker1+2+3 loss block default");
}

static void test_invalid_magic_restore(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    uint8_t erased[FAKE_PAGE_SIZE];

    fake_init(&f);
    memset(f.cfg, 0xFF, sizeof(f.cfg));
    memset(erased, 0xFF, sizeof(erased));
    f.erase_count = 0u;
    f.write_count = 0u;

    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_load(&desc) == RM_OK, "load erased page");
    check(fi_descriptor_magic_valid(&desc), "erased page repaired magic");
    check(desc.raw[FI_DESC_STATUS_OFF] == 1u, "repaired status = 1");
    check(desc.raw[0x08] == 0u, "field byte 0xFF clamped");
    check(f.erase_count == 1u, "repair saves page");
    check(f.write_count == 6u, "repair programs page in six stages");
}

static void test_bounds(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    uint8_t block[FI_DESC_BLOCK_LEN];
    uint8_t before[FI_DESC_BLOCK_LEN];
    uint8_t info[FI_DESC_INFO_LEN];

    fake_init(&f);
    fi_descriptor_init(&desc, &f.hal);

    check(fi_descriptor_set_mode(&desc, 0u) == RM_ERR_PARAM, "mode 0 rejected");
    check(fi_descriptor_set_mode(&desc, 3u) == RM_ERR_PARAM, "mode 3 rejected");
    check(fi_descriptor_mode(&desc) == 0u, "mode unchanged");

    memcpy(before, fi_descriptor_block(&desc), sizeof(before));
    memset(block, 0, sizeof(block));
    check(fi_descriptor_set_block(&desc, block) == RM_ERR_PARAM,
          "block bad magic rejected");
    check(memcmp(before, fi_descriptor_block(&desc), sizeof(before)) == 0,
          "block unchanged on bad magic");

    make_block(block, 0x77u);
    check(fi_descriptor_set_block(&desc, block) == RM_OK,
          "block good magic accepted");
    check(fi_descriptor_block(&desc)[5] == 0x77u, "block copied");

    check(fi_descriptor_set_request(&desc, 3u, 0u, 1u, 2u) == RM_ERR_PARAM,
          "block index 3 rejected");
    check(fi_descriptor_set_request(&desc, 0u, 2u, 1u, 2u) == RM_ERR_PARAM,
          "half 2 rejected");
    check(fi_descriptor_set_request(&desc, 2u, 1u, 0x81u, 0x45u) == RM_OK,
          "request accepted");
    check(desc.request[0x00] == 0x81u, "request sender type");
    check(desc.request[0x01] == 0x02u, "request sender id high bits");
    check(desc.request[0x02] == 0x05u, "request sender id low bits");
    check(desc.request[0x03] == 2u && desc.request[0x04] == 1u,
          "request block/half");
    check(desc.request[0x05] == 1u && desc.request[0x06] == 0u,
          "request pending flags");
    check(desc.raw[0x00] != 0x81u,
          "request does not overwrite persistent mirrors");

    check(fi_descriptor_set_block(NULL, block) == RM_ERR_PARAM, "null desc");
    check(fi_descriptor_get_info(&desc, info) == RM_OK, "info bounds");
}

static void test_config_merge(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    uint8_t info[FI_DESC_INFO_LEN];

    fake_init(&f);
    memset(f.page, 0, sizeof(f.page)); /* magic/status invalid */
    f.cfg[0] = 0x44u;
    f.cfg[1] = 0x33u;
    f.cfg[2] = 0x22u;
    f.cfg[3] = 0x11u; /* 0x11223344 LE */
    f.cfg[4] = 0x88u;
    f.cfg[5] = 0x77u;
    f.cfg[6] = 0x66u;
    f.cfg[7] = 0x55u; /* 0x55667788 LE */

    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_load(&desc) == RM_OK, "config merge load");
    check(rm_get_le32(&desc.raw[0]) == 0x11223344u, "mirror 0 from config");
    check(rm_get_le32(&desc.raw[4]) == 0x55667788u, "mirror 1 from config");
    check(f.write_count == 6u, "config change saved once");
    check(fi_descriptor_get_info(&desc, info) == RM_OK, "info after merge");
    check(rm_get_le32(&info[0]) == 0x11223344u, "backup 0");
    check(rm_get_le32(&info[4]) == 0x55667788u, "backup 1");
}

/* Power loss after the data writes but before the magic commit must leave an
 * invalid page, and the next boot must publish defaults instead of a mix of
 * the new field/mode/block and the old config. */
static void test_half_written_page(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    fi_descriptor_t reloaded;
    uint8_t block[FI_DESC_BLOCK_LEN];

    fake_init(&f);
    f.cfg[0] = 0x11u;
    f.cfg[1] = 0x22u;
    f.cfg[2] = 0x33u;
    f.cfg[3] = 0x44u;

    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_set_mode(&desc, 2u) == RM_OK, "half set mode");
    make_block(block, 0x5Au);
    check(fi_descriptor_set_block(&desc, block) == RM_OK, "half set block");
    f.fail_write_number = 6u; /* magic commit fails */
    check(fi_descriptor_save(&desc) == RM_ERR_IO, "half save fails");
    check(rm_get_le32(&f.page[FI_DESC_BLOCK_OFF]) != FI_DESC_MAGIC,
          "page has no committed magic");
    check(f.page[0x08] == 0u && f.page[0x09] == 2u,
          "partial page did write field/mode");

    f.fail_write_number = 0u;
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "half reload repairs");
    check(fi_descriptor_magic_valid(&reloaded), "half repair magic");
    check(fi_descriptor_mode(&reloaded) == 0u,
          "half page mode not published");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "half page block not published");
    check(rm_get_le32(&reloaded.raw[0]) == 0x44332211u,
          "half page config mirror applied");
    check(fi_descriptor_magic_valid(&reloaded), "half repaired image saved");
}

/* A page saved by this firmware carries a format tag written immediately
 * before the magic commit.  If a partial erase removes every commit copy
 * while leaving the last-written magic (the physically likely case), the
 * tag still identifies the page as new-format and it must be discarded.
 * A page without the tag stays readable as legacy even when no commit copy
 * survives. */
static void test_format_tag(void)
{
    fake_flash_t f;
    fi_descriptor_t desc;
    fi_descriptor_t reloaded;
    uint8_t block[FI_DESC_BLOCK_LEN];

    fake_init(&f);
    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_set_mode(&desc, 2u) == RM_OK, "tag set mode");
    make_block(block, 0x5Au);
    check(fi_descriptor_set_block(&desc, block) == RM_OK, "tag set block");
    check(fi_descriptor_save(&desc) == RM_OK, "tag save");
    check(rm_get_le32(&f.page[FI_DESC_FORMAT_OFF]) == FI_DESC_FORMAT_MAGIC,
          "tag programmed");

    /* Spare the magic but lose the data byte and all four commit copies. */
    f.page[0x0Fu] = 0xFFu;
    memset(&f.page[0x33u], 0xFF, 4u);
    memset(&f.page[0x56u], 0xFF, 4u);
    memset(&f.page[0x80u], 0xFF, 4u);
    memset(&f.page[0xB0u], 0xFF, 4u);
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "tag loss reload");
    check(fi_descriptor_mode(&reloaded) == 0u,
          "tagged page without copies not published");
    check(fi_descriptor_block(&reloaded)[5] == 0u,
          "tagged page block not published");

    /* Same primary image with the tag erased is a legacy page. */
    fake_init(&f);
    fi_descriptor_init(&desc, &f.hal);
    check(fi_descriptor_set_mode(&desc, 2u) == RM_OK, "legacy set mode");
    make_block(block, 0x5Au);
    check(fi_descriptor_set_block(&desc, block) == RM_OK, "legacy set block");
    check(fi_descriptor_save(&desc) == RM_OK, "legacy save");
    memset(&f.page[0x33u], 0xFF, 4u);
    memset(&f.page[0x56u], 0xFF, 4u);
    memset(&f.page[0x80u], 0xFF, 4u);
    memset(&f.page[0xB0u], 0xFF, 4u);
    memset(&f.page[FI_DESC_FORMAT_OFF], 0xFF, 4u);
    fi_descriptor_init(&reloaded, &f.hal);
    check(fi_descriptor_load(&reloaded) == RM_OK, "legacy reload");
    check(fi_descriptor_mode(&reloaded) == 2u, "legacy mode kept");
    check(fi_descriptor_block(&reloaded)[5] == 0x5Au,
          "legacy block kept");
}

int main(void)
{
    test_save_load_roundtrip();
    test_invalid_magic_restore();
    test_bounds();
    test_config_merge();
    test_half_written_page();
    test_format_tag();

    printf("fi_descriptor: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
