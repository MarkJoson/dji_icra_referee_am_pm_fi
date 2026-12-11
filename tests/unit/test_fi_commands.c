#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_commands.h"
#include "fi/fi_descriptor.h"
#include "fi/fi_led.h"
#include "fi/fi_report.h"
#include "rm/core/endian.h"

#define CMD_PAGE_SIZE 0x400u

typedef struct {
    fi_hal_t hal;
    uint8_t page[CMD_PAGE_SIZE];
    uint8_t cfg[FI_CFG_LEN];
    uint8_t uid[16];
    unsigned erases;
    unsigned writes;
} fake_flash_t;

typedef struct {
    fi_hal_t hal;
    uint8_t pa[16];
    uint8_t pb[16];
    unsigned writes;
} fake_gpio_t;

typedef struct {
    unsigned count;
    uint16_t cmd;
    uint8_t flags;
    size_t len;
    uint8_t payload[32];
} reply_capture_t;

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

static rm_err_t flash_read_cb(void *ctx, uint32_t addr, void *dst, size_t len)
{
    fake_flash_t *f = (fake_flash_t *)ctx;

    if ((addr >= FI_DESC_FLASH_ADDR) &&
        ((addr - FI_DESC_FLASH_ADDR) + len <= sizeof(f->page))) {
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

static rm_err_t flash_write_cb(void *ctx, uint32_t addr, const void *src,
                               size_t len)
{
    fake_flash_t *f = (fake_flash_t *)ctx;
    uint32_t off;

    if ((addr < FI_DESC_FLASH_ADDR) ||
        ((addr - FI_DESC_FLASH_ADDR) + len > sizeof(f->page))) {
        return RM_ERR_PARAM;
    }
    off = addr - FI_DESC_FLASH_ADDR;
    memcpy(&f->page[off], src, len);
    f->writes++;
    return RM_OK;
}

static rm_err_t flash_erase_cb(void *ctx, uint32_t addr)
{
    fake_flash_t *f = (fake_flash_t *)ctx;

    if (addr != FI_DESC_FLASH_ADDR) {
        return RM_ERR_PARAM;
    }
    memset(f->page, 0xFF, sizeof(f->page));
    f->erases++;
    return RM_OK;
}

static rm_err_t gpio_cb(void *ctx, uint8_t port, uint16_t pins, bool high)
{
    fake_gpio_t *g = (fake_gpio_t *)ctx;
    uint8_t level = high ? 1u : 0u;
    unsigned i;

    g->writes++;
    for (i = 0u; i < 16u; ++i) {
        if ((pins & (uint16_t)(1u << i)) != 0u) {
            if (port == FI_HAL_GPIOA) {
                g->pa[i] = level;
            } else if (port == FI_HAL_GPIOB) {
                g->pb[i] = level;
            }
        }
    }
    return RM_OK;
}

static rm_err_t reply_cb(void *ctx, uint16_t cmd, uint8_t flags,
                         const uint8_t *payload, size_t len)
{
    reply_capture_t *rep = (reply_capture_t *)ctx;

    if (len > sizeof(rep->payload)) {
        return RM_ERR_LEN;
    }
    rep->count++;
    rep->cmd = cmd;
    rep->flags = flags;
    rep->len = len;
    if ((payload != NULL) && (len != 0u)) {
        memcpy(rep->payload, payload, len);
    }
    return RM_OK;
}

static fi_cmd_frame_t make_frame(uint16_t cmd, const uint8_t *payload,
                                 size_t len)
{
    fi_cmd_frame_t frame;

    memset(&frame, 0, sizeof(frame));
    frame.cmd = cmd;
    frame.payload = payload;
    frame.payload_len = len;
    /* Broadcast receiver, matching the frames accepted by the LAN tests. */
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    return frame;
}

static void setup(fake_flash_t *f, fake_gpio_t *g, fi_descriptor_t *desc,
                  fi_led_t *led, fi_commands_t *cmds, reply_capture_t *rep)
{
    memset(f, 0, sizeof(*f));
    memset(f->page, 0xFF, sizeof(f->page));
    f->hal.ctx = f;
    f->hal.flash_read = flash_read_cb;
    f->hal.flash_write = flash_write_cb;
    f->hal.flash_erase_page = flash_erase_cb;

    memset(g, 0, sizeof(*g));
    g->hal.ctx = g;
    g->hal.gpio_write = gpio_cb;

    memset(rep, 0, sizeof(*rep));
    fi_descriptor_init(desc, &f->hal);
    fi_led_init(led, &g->hal);
    fi_commands_init(cmds, &g->hal, NULL, led, desc, reply_cb, rep);
}

static void test_reject_unknown_and_lengths(void)
{
    fake_flash_t f;
    fake_gpio_t g;
    fi_descriptor_t desc;
    fi_led_t led;
    fi_commands_t cmds;
    reply_capture_t rep;
    uint8_t payload[32];
    uint8_t snapshot[32];
    uint8_t mode_snapshot[FI_LED_MODE_BYTES];
    fi_cmd_frame_t frame;

    setup(&f, &g, &desc, &led, &cmds, &rep);
    memset(payload, 0x11, sizeof(payload));

    frame = make_frame(0x1234u, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_NOT_FOUND,
          "unknown command rejected");

    memcpy(snapshot, desc.raw, 8u);
    frame = make_frame(FI_CMD_SET_ADDRESS, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x04 short");
    check(cmds.robot_type == 0xFFu && cmds.robot_id == 0xFFu,
          "0x04 no side effect");

    memcpy(mode_snapshot, led.mode, sizeof(mode_snapshot));
    frame = make_frame(FI_CMD_SET_LED_MODE, payload, 2u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x05 short");
    check(memcmp(mode_snapshot, led.mode, sizeof(mode_snapshot)) == 0,
          "0x05 no side effect");

    frame = make_frame(FI_CMD_LED_DIRECT, payload, 3u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x2B short");
    check(g.writes == 0u, "0x2B no GPIO side effect");

    frame = make_frame(FI_CMD_WRITE_DESC, payload, FI_DESC_BLOCK_LEN - 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x31 short");
    check(memcmp(snapshot, desc.raw, 8u) == 0, "0x31 no side effect");

    frame = make_frame(FI_CMD_READ_DESC, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x32 extra");
    check(rep.count == 0u, "0x32 no reply");

    frame = make_frame(FI_CMD_DEVICE_INFO, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x80 extra");
    check(rep.count == 0u, "0x80 no reply");

    frame = make_frame(FI_CMD_RESET, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x85 extra");
    check(!cmds.reset_requested, "0x85 no side effect");

    frame = make_frame(FI_CMD_MODE, payload, 2u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x1500 extra");
    check(fi_descriptor_mode(&desc) == 0u, "0x1500 no side effect");

    frame = make_frame(FI_CMD_WRITE_UID, payload, FI_RFID_UID_LEN - 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x1605 short");
    check(!cmds.write_pending, "0x1605 no side effect");
    check(desc.request[0x05] == 0u && desc.request[0x06] == 0u,
          "0x1605 descriptor flags untouched");

    memcpy(snapshot, &desc.raw[0], 8u);
    frame = make_frame(FI_CMD_WRITE_MODE, payload, 1u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_LEN, "0x1606 short");
    check(memcmp(snapshot, &desc.raw[0], 8u) == 0,
          "0x1606 no side effect");
}

static void test_valid_commands(void)
{
    fake_flash_t f;
    fake_gpio_t g;
    fi_descriptor_t desc;
    fi_led_t led;
    fi_commands_t cmds;
    reply_capture_t rep;
    uint8_t payload[32];
    uint8_t block[FI_DESC_BLOCK_LEN];
    static const uint8_t uid[FI_DESC_UID_LEN] = {
        0xDEu, 0xADu, 0xBEu, 0xEFu, 0x01u, 0x02u,
        0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u};
    fi_cmd_frame_t frame;

    setup(&f, &g, &desc, &led, &cmds, &rep);

    payload[0] = 9u;
    payload[1] = 8u;
    frame = make_frame(FI_CMD_SET_ADDRESS, payload, 2u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x04 accepted");
    check(cmds.robot_type == 9u && cmds.robot_id == 8u, "0x04 robot address");
    check(cmds.local_type == 4u && cmds.local_id == 0u,
          "0x04 receiver address");

    payload[0] = 1u;
    payload[1] = 2u;
    payload[2] = 3u;
    frame = make_frame(FI_CMD_SET_LED_MODE, payload, 3u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x05 accepted");
    check(led.mode[0] == 1u && led.mode[1] == 2u && led.mode[2] == 3u,
          "0x05 mode bytes");
    check(g.pb[5] == 1u && g.pb[3] == 1u && g.pb[4] == 1u,
          "0x05 mode 1 applies outputs");

    payload[0] = 0u;
    payload[1] = 1u;
    payload[2] = 0u;
    frame = make_frame(FI_CMD_SET_LED_MODE, payload, 3u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x05 mode 0");
    check(g.pb[5] == 0u && g.pb[3] == 1u && g.pb[4] == 0u,
          "0x05 PB5/PB3/PB4 mapping");

    payload[0] = 1u;
    payload[1] = 1u;
    payload[2] = 0u;
    payload[3] = 1u;
    frame = make_frame(FI_CMD_LED_DIRECT, payload, 4u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x2B accepted");
    check(g.pb[5] == 1u && g.pb[3] == 0u && g.pb[4] == 1u,
          "0x2B direct mapping");

    memset(block, 0, sizeof(block));
    rm_put_le32(block, FI_DESC_MAGIC);
    block[4] = 1u;
    block[5] = 0x5Au;
    frame = make_frame(FI_CMD_WRITE_DESC, block, sizeof(block));
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x31 accepted");
    check(fi_descriptor_block(&desc)[5] == 0x5Au, "0x31 block updated");
    check(f.erases == 1u && f.writes == 6u, "0x31 saved");

    frame = make_frame(FI_CMD_READ_DESC, NULL, 0u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x32 accepted");
    check(rep.count == 1u && rep.cmd == 0x0033u, "0x32 replies 0x33");
    check(rep.flags == FI_REPORT_FLAGS_XTEA, "0x33 XTEA flag");
    check(rep.len == FI_DESC_BLOCK_LEN, "0x33 length");
    check(rep.payload[5] == 0x5Au, "0x33 block payload");

    fi_descriptor_set_device_uid(&desc, uid);
    frame = make_frame(FI_CMD_DEVICE_INFO, NULL, 0u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x80 accepted");
    check(rep.count == 2u && rep.cmd == FI_CMD_DEVICE_INFO, "0x80 reply cmd");
    check(rep.len == FI_DESC_INFO_LEN, "0x80 reply length");
    check(memcmp(&rep.payload[8], uid, FI_RFID_UID_LEN) == 0,
          "0x80 reply uid");

    frame = make_frame(FI_CMD_WRITE_UID, uid, FI_RFID_UID_LEN);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1605 accepted");
    check(memcmp(cmds.write_uid, uid, FI_RFID_UID_LEN) == 0,
          "0x1605 stored UID");
    check(cmds.write_pending && !cmds.read_pending, "0x1605 flags");
    check(desc.request[0x05] == 0u && desc.request[0x06] == 1u,
          "0x1605 descriptor flags");

    payload[0] = 2u;
    payload[1] = 1u;
    frame = make_frame(FI_CMD_WRITE_MODE, payload, 2u);
    frame.sender_type = 0x81u;
    frame.sender_id = 0x45u;
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1606 accepted");
    check(desc.request[0x00] == 0x81u && desc.request[0x01] == 0x02u &&
              desc.request[0x02] == 0x05u,
          "0x1606 sender split");
    check(desc.request[0x03] == 2u && desc.request[0x04] == 1u,
          "0x1606 block/half");
    check(desc.request[0x05] == 1u && desc.request[0x06] == 0u,
          "0x1606 pending flags");

    payload[0] = 3u;
    payload[1] = 0u;
    frame = make_frame(FI_CMD_WRITE_MODE, payload, 2u);
    check(fi_commands_handle(&cmds, &frame) == RM_ERR_PARAM,
          "0x1606 block 3 rejected");
    check(desc.raw[0x03] == 2u, "0x1606 invalid leaves block");
    check(!cmds.write_pending && cmds.read_pending,
          "0x1606 invalid exits write mode");
    check(desc.request[0x05] == 1u && desc.request[0x06] == 0u,
          "0x1606 invalid still switches flags");

    frame = make_frame(FI_CMD_MODE, payload, 1u);
    frame.sender_type = 1u;
    frame.robot_id = 50u;
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1500 mode 1");
    check(fi_descriptor_mode(&desc) == 1u, "0x1500 set mode 1");
    check(f.erases == 2u, "0x1500 saved mode");

    frame.sender_type = 1u;
    frame.robot_id = 150u;
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1500 mode 2");
    check(fi_descriptor_mode(&desc) == 2u, "0x1500 set mode 2");

    frame.sender_type = 2u;
    frame.robot_id = 50u;
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1500 wrong sender");
    check(fi_descriptor_mode(&desc) == 2u, "0x1500 ignored");

    frame.sender_type = 1u;
    frame.robot_id = 100u;
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x1500 gap value");
    check(fi_descriptor_mode(&desc) == 2u, "0x1500 gap ignored");

    frame = make_frame(FI_CMD_RESET, NULL, 0u);
    check(fi_commands_handle(&cmds, &frame) == RM_OK, "0x85 accepted");
    check(cmds.reset_requested, "0x85 reset flag");
}

int main(void)
{
    test_reject_unknown_and_lengths();
    test_valid_commands();

    printf("fi_commands: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
