#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_commands.h"
#include "fi/fi_descriptor.h"
#include "fi/fi_hal.h"
#include "fi/fi_led.h"
#include "fi/fi_report.h"
#include "fi/fi_scheduler.h"
#include "fi/fi_uid_queue.h"
#include "mock_fi_hal.h"
#include "rm/types.h"

static int failures;
static int reply_count;
static int report_count;
static uint16_t last_reply_cmd;
static int work_count;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

static rm_err_t reply_cb(void *ctx, uint16_t cmd, uint8_t flags,
                         const uint8_t *payload, size_t len)
{
    (void)ctx;
    (void)flags;
    (void)payload;
    (void)len;
    reply_count++;
    last_reply_cmd = cmd;
    return RM_OK;
}

static rm_err_t report_cb(void *ctx, uint16_t cmd, uint8_t flags,
                          const uint8_t *payload, size_t len)
{
    (void)ctx;
    (void)flags;
    (void)payload;
    (void)len;
    report_count++;
    last_reply_cmd = cmd;
    return RM_OK;
}

static void work_cb(void *ctx)
{
    (void)ctx;
    work_count++;
}

int main(void)
{
    mock_fi_hal_t mock;
    const fi_hal_t *hal;
    fi_descriptor_t desc;
    fi_led_t led;
    fi_uid_queue_t queue;
    fi_reporter_t reporter;
    fi_commands_t commands;
    fi_scheduler_t scheduler;
    fi_cmd_frame_t frame;
    uint8_t uid_a[FI_UID_LEN] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    uint8_t uid_b[FI_UID_LEN] = {8u, 7u, 6u, 5u, 4u, 3u, 2u, 1u};
    uint8_t uid_out[FI_UID_LEN];
    uint8_t device_uid[FI_DESC_UID_LEN];
    rm_err_t rc;
    size_t i;

    mock_fi_hal_init(&mock);
    hal = mock_fi_hal_ops(&mock);

    fi_descriptor_init(&desc, hal);
    rc = fi_descriptor_load(&desc);
    check(rc == RM_OK, "descriptor load");
    for (i = 0u; i < sizeof(device_uid); ++i) {
        device_uid[i] = (uint8_t)(0x10u + i);
    }
    fi_descriptor_set_device_uid(&desc, device_uid);
    check(fi_descriptor_mode(&desc) <= 2u, "descriptor mode");

    fi_led_init(&led, hal);
    check(fi_led_direct(&led, (const uint8_t[]){1u, 1u, 0u, 1u}) == RM_OK,
          "led direct");
    check((mock.gpio_state[FI_HAL_GPIOB] &
           (FI_HAL_PB5 | FI_HAL_PB3 | FI_HAL_PB4)) != 0u,
          "led gpio applied");

    fi_uid_queue_init(&queue);
    check(fi_uid_queue_add(&queue, uid_a) == FI_UID_ADDED, "uid add a");
    check(fi_uid_queue_add(&queue, uid_a) == FI_UID_DUPLICATE,
          "uid duplicate");
    check(fi_uid_queue_add(&queue, uid_b) == FI_UID_ADDED, "uid add b");
    check(fi_uid_queue_count(&queue) == 2u, "uid count");
    check(fi_uid_queue_pop(&queue, uid_out) && memcmp(uid_out, uid_a, 8) == 0,
          "uid pop a");

    fi_report_init(&reporter, &queue, report_cb, NULL);
    check(fi_report_drain(&reporter, 4u, FI_REPORT_FLAGS_XTEA) == RM_OK, "report drain");
    check(report_count == 1, "report one uid");
    check(fi_report_heartbeat(&reporter) == RM_OK, "report heartbeat");

    fi_commands_init(&commands, hal, NULL, &led, &desc, reply_cb, NULL);
    memset(&frame, 0, sizeof(frame));
    frame.cmd = FI_CMD_DEVICE_INFO;
    frame.robot_type = 1u;
    frame.robot_id = 1u;
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    rc = fi_commands_handle(&commands, &frame);
    check(rc == RM_OK && last_reply_cmd == FI_CMD_DEVICE_INFO,
          "device info reply");

    memset(&frame, 0, sizeof(frame));
    frame.cmd = FI_CMD_READ_DESC;
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    rc = fi_commands_handle(&commands, &frame);
    check(rc == RM_OK && last_reply_cmd == 0x0033u, "read descriptor reply");

    fi_scheduler_init(&scheduler, hal);
    check(fi_scheduler_register(&scheduler, 10u, work_cb, NULL) == RM_OK,
          "scheduler register");
    check(fi_scheduler_poll(&scheduler, 0u) == RM_OK, "scheduler start");
    check(fi_scheduler_poll(&scheduler, 10u) == RM_OK, "scheduler poll");
    check(work_count == 1, "scheduler work fired");

    printf("fi_host: %s (replies=%d reports=%d work=%d)\n",
           failures == 0 ? "PASS" : "FAIL", reply_count, report_count,
           work_count);
    return failures == 0 ? 0 : 1;
}
