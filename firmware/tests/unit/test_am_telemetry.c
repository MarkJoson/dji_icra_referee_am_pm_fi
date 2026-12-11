#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_selftest.h"
#include "am/am_telemetry.h"
#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "test_am_common.h"

static const uint8_t k_uid[AM_PARAMS_UID_SIZE] = {
    0x40u, 0x41u, 0x42u, 0x43u, 0x44u, 0x45u,
    0x46u, 0x47u, 0x48u, 0x49u, 0x4Au, 0x4Bu};

typedef struct {
    uint32_t now;
    uint8_t boot[0x2C];
    bool boot_readable;
    bool repair_ok;
    unsigned repair_calls;
    bool fault;

    unsigned can_count;
    bool can_fail;
    unsigned can_fail_from;
    uint32_t can_id[8];
    uint8_t can_len[8];
    uint8_t can_data[8][8];

    unsigned tx_count;
    uint16_t tx_cmd[8];
    size_t tx_len[8];
    uint8_t tx_data[8][300];
} mock_t;

static uint32_t mock_now(void *ctx)
{
    return ((mock_t *)ctx)->now;
}

static rm_err_t mock_can_send(void *ctx, uint32_t id, const uint8_t *data,
                              size_t len)
{
    mock_t *m = (mock_t *)ctx;
    unsigned idx;

    if ((len > 8u) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_LEN;
    }
    if (m->can_fail && (m->can_count >= m->can_fail_from)) {
        return RM_ERR_BUSY;
    }
    idx = m->can_count % 8u;
    m->can_id[idx] = id;
    m->can_len[idx] = (uint8_t)len;
    if (len > 0u) {
        memcpy(m->can_data[idx], data, len);
    }
    m->can_count++;
    return RM_OK;
}

static rm_err_t mock_tx(void *user, uint16_t cmd, const uint8_t *data,
                        size_t len)
{
    mock_t *m = (mock_t *)user;
    unsigned idx;

    if (len > 300u) {
        return RM_ERR_LEN;
    }
    idx = m->tx_count % 8u;
    m->tx_cmd[idx] = cmd;
    m->tx_len[idx] = len;
    if (len > 0u && data != NULL) {
        memcpy(m->tx_data[idx], data, len);
    }
    m->tx_count++;
    return RM_OK;
}

static rm_err_t mock_flash_read(void *ctx, am_flash_page_t page,
                                uint32_t offset, void *buf, size_t len)
{
    mock_t *m = (mock_t *)ctx;

    if ((page != AM_FLASH_PAGE_BOOT_META) || !m->boot_readable) {
        return RM_ERR_IO;
    }
    if ((size_t)offset + len > sizeof(m->boot)) {
        return RM_ERR_LEN;
    }
    memcpy(buf, &m->boot[offset], len);
    return RM_OK;
}

static rm_err_t mock_repair(void *ctx)
{
    mock_t *m = (mock_t *)ctx;

    m->repair_calls++;
    return m->repair_ok ? RM_OK : RM_ERR_IO;
}

static void mock_fault(void *ctx, bool active)
{
    ((mock_t *)ctx)->fault = active;
}

static void mock_hal(am_hal_t *hal, mock_t *m)
{
    memset(hal, 0, sizeof(*hal));
    hal->ctx = m;
    hal->now_ms = mock_now;
    hal->can_send = mock_can_send;
    hal->flash_read_page = mock_flash_read;
    hal->fault_indicate = mock_fault;
    hal->option_byte_repair = mock_repair;
}

static int test_telemetry_raw_and_scheduling(void)
{
    static mock_t mock;
    static am_params_t params;
    am_hal_t hal;
    am_telemetry_t tel;
    const uint16_t means[4] = {100u, 200u, 300u, 400u};
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    mock_hal(&hal, &mock);
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "telemetry params init");
    fails += am_test_check(am_telemetry_init(&tel, &hal, &params, mock_tx,
                                              &mock, k_uid) == RM_OK,
                           "telemetry init");

    fails += am_test_check(am_telemetry_on_dma(&tel, 100u, means, 1.5f) ==
                               RM_OK,
                           "dma report 1");
    fails += am_test_check(mock.can_count == 1u, "0x100 only at start");
    fails += am_test_check(mock.can_id[0] == AM_CAN_ID_DMA, "0x100 id");
    fails += am_test_check(mock.can_len[0] == 8u, "0x100 length");
    fails += am_test_check(rm_get_le16(&mock.can_data[0][0]) == 100u,
                           "0x100 channel 0");
    fails += am_test_check(rm_get_le16(&mock.can_data[0][6]) == 400u,
                           "0x100 channel 3");

    fails += am_test_check(am_telemetry_on_dma(&tel, 200u, means, 2.5f) ==
                               RM_OK,
                           "dma report 2");
    fails += am_test_check(mock.can_count == 2u, "0x152 still rate limited");
    fails += am_test_check(am_telemetry_on_dma(&tel, 600u, means, 3.5f) ==
                               RM_OK,
                           "dma report 3");
    fails += am_test_check(mock.can_count == 4u, "0x152 after 500 ms");
    fails += am_test_check(mock.can_id[3] == AM_CAN_ID_DMA_SCALED,
                           "0x152 id");
    fails += am_test_check(rm_get_le_f32(&mock.can_data[3][0]) == 3.5f,
                           "0x152 scaled delta");

    fails += am_test_check(am_telemetry_report_attack(&tel, 1u, 2u) == RM_OK,
                           "attack event sent");
    fails += am_test_check(mock.can_id[mock.can_count - 1u] ==
                               AM_CAN_ID_ATTACK,
                           "0x150 id");
    fails += am_test_check(mock.can_len[mock.can_count - 1u] == 0u,
                           "0x150 zero-length");
    fails += am_test_check(am_telemetry_report_startup(&tel, 1u) == RM_OK,
                           "startup event sent");
    fails += am_test_check(mock.can_id[mock.can_count - 1u] ==
                               AM_CAN_ID_STARTUP,
                           "0x151 id");
    return fails;
}

static int test_telemetry_uid_and_status(void)
{
    static mock_t mock;
    static am_params_t params;
    am_hal_t hal;
    am_telemetry_t tel;
    int fails = 0;
    uint8_t expect_crc;

    memset(&mock, 0, sizeof(mock));
    mock_hal(&hal, &mock);
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "uid params init");
    fails += am_test_check(am_telemetry_init(&tel, &hal, &params, mock_tx,
                                              &mock, k_uid) == RM_OK,
                           "uid telemetry init");

    fails += am_test_check(am_telemetry_send_uid(&tel, 2u) == RM_OK,
                           "uid send");
    fails += am_test_check(mock.can_count == 2u, "uid split into 8+5");
    fails += am_test_check(mock.can_id[0] ==
                               (((0x240u + 2u) & 0x7FFu) << 18),
                           "extended UID id");
    fails += am_test_check(mock.can_id[1] ==
                               ((((0x240u + 2u) & 0x7FFu) << 18) | 1u),
                           "extended UID fragment bit");
    fails += am_test_check(mock.can_len[0] == 8u, "uid first chunk");
    fails += am_test_check(mock.can_len[1] == 5u, "uid second chunk");
    expect_crc = rm_crc8_calc(k_uid, 12u, (uint8_t)RM_CRC8_SEED);
    fails += am_test_check(mock.can_data[1][4] == expect_crc,
                           "uid crc8 tail");

    /* A BUSY second fragment is retried by the tick without resending the
     * first; a BUSY first fragment is retried as a whole later. */
    {
        am_telemetry_t retry;

        memset(&mock, 0, sizeof(mock));
        mock_hal(&hal, &mock);
        fails += am_test_check(am_telemetry_init(&retry, &hal, &params,
                                                 mock_tx, &mock, k_uid) ==
                                   RM_OK,
                               "uid retry init");
        mock.can_fail = true;
        mock.can_fail_from = 1u;
        fails += am_test_check(am_telemetry_send_uid(&retry, 2u) ==
                                   RM_ERR_BUSY,
                               "uid second fragment busy");
        fails += am_test_check(retry.uid_tx_stage == 2u,
                               "uid second fragment pending");
        mock.can_fail = false;
        fails += am_test_check(am_telemetry_tick(&retry, 1u) == RM_OK,
                               "uid retry tick");
        fails += am_test_check(mock.can_count == 2u,
                               "uid retry sent only remaining fragment");

        memset(&mock, 0, sizeof(mock));
        mock_hal(&hal, &mock);
        fails += am_test_check(am_telemetry_init(&retry, &hal, &params,
                                                 mock_tx, &mock, k_uid) ==
                                   RM_OK,
                               "uid retry init 2");
        mock.can_fail = true;
        mock.can_fail_from = 0u;
        fails += am_test_check(am_telemetry_send_uid(&retry, 2u) ==
                                   RM_ERR_BUSY,
                               "uid first fragment busy");
        fails += am_test_check(retry.uid_tx_stage == 1u,
                               "uid first fragment pending");
        mock.can_fail = false;
        fails += am_test_check(am_telemetry_tick(&retry, 1u) == RM_OK,
                               "uid first retry tick");
        fails += am_test_check(mock.can_count == 2u,
                               "uid retry sent both fragments once");
    }

    fails += am_test_check(am_telemetry_tick(&tel, 499u) == RM_OK,
                           "status not yet");
    fails += am_test_check(am_telemetry_tick(&tel, 500u) == RM_OK,
                           "status tick");
    fails += am_test_check(mock.can_id[mock.can_count - 1u] ==
                               AM_CAN_ID_LED_STATUS,
                           "0x350 id");
    fails += am_test_check(mock.can_data[mock.can_count - 1u][0] ==
                               (uint8_t)(AM_PARAMS_DEFAULT_GROUP + 1u),
                           "0x350 group+1");
    fails += am_test_check(am_telemetry_tick(&tel, 1000u) == RM_OK,
                           "status one-shot");
    fails += am_test_check(mock.can_count == 3u, "0x350 sent once");
    return fails;
}

static int test_telemetry_errors_and_led(void)
{
    static mock_t mock;
    static am_params_t params;
    am_hal_t hal;
    am_telemetry_t tel;
    uint8_t detail[2] = {0x01u, 0x02u};
    uint8_t frame[0x103];
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    memset(frame, 0x33, sizeof(frame));
    mock_hal(&hal, &mock);
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "err params init");
    fails += am_test_check(am_telemetry_init(&tel, &hal, &params, mock_tx,
                                              &mock, k_uid) == RM_OK,
                           "err telemetry init");
    mock.now = 1000u;
    fails += am_test_check(am_telemetry_send_error(&tel, detail, 2u, 50u) ==
                               RM_OK,
                           "0x1101 queued");
    fails += am_test_check(am_telemetry_tick(&tel, 1099u) == RM_OK,
                           "0x1101 not yet due");
    fails += am_test_check(mock.tx_count == 0u, "0x1101 delayed");
    fails += am_test_check(am_telemetry_tick(&tel, 1100u) == RM_OK,
                           "0x1101 due");
    fails += am_test_check((mock.tx_count == 1u) &&
                               (mock.tx_cmd[0] == AM_CAN_ID_ERROR_REPORT),
                           "0x1101 sent");
    fails += am_test_check(mock.tx_len[0] == 2u, "0x1101 length");

    fails += am_test_check(am_telemetry_send_error_log(&tel, 0x22u, detail,
                                                       2u) == RM_OK,
                           "0x2C log");
    fails += am_test_check(mock.tx_cmd[1] == AM_CAN_ID_ERROR_LOG, "0x2C id");
    fails += am_test_check((mock.tx_len[1] == 12u) &&
                               (memcmp(mock.tx_data[1], "err 22 01 02", 12u) ==
                                0),
                           "0x2C text");

    fails += am_test_check(am_telemetry_send_led_frame(
                               &tel, AM_CAN_ID_LED_FRAME_DATA, frame,
                               sizeof(frame)) == RM_OK,
                           "0x100C long frame via tx");
    fails += am_test_check(mock.tx_cmd[2] == 0x100Cu, "0x100C cmd");
    fails += am_test_check(mock.tx_len[2] == sizeof(frame), "0x100C length");
    fails += am_test_check(am_telemetry_send_led_frame(
                               &tel, 0x9999u, frame, 1u) ==
                               RM_ERR_UNSUPPORTED,
                           "led frame rejects unknown cmd");
    fails += am_test_check(am_telemetry_send_error(&tel, detail, 9u, 0u) ==
                               RM_ERR_LEN,
                           "0x1101 rejects overlong payload");
    return fails;
}

static void boot_defaults(mock_t *mock, bool magic_ok)
{
    uint8_t *meta = mock->boot;

    memset(meta, 0, sizeof(mock->boot));
    meta[0] = 0x2Cu;
    meta[0x28] = 0x00u;
    meta[0x29] = 0x01u;
    meta[0x2A] = 0x09u;
    meta[0x2B] = magic_ok ? 0x97u : 0x00u;
}

static int test_selftest_boot(void)
{
    static mock_t mock;
    am_hal_t hal;
    am_selftest_t st;
    bool repaired = false;
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    mock_hal(&hal, &mock);
    boot_defaults(&mock, true);
    mock.boot_readable = true;
    fails += am_test_check(am_selftest_init(&st, &hal, NULL) == RM_OK,
                           "selftest init");
    fails += am_test_check(am_selftest_boot_check(&st, k_uid, &repaired) ==
                               RM_OK,
                           "boot magic ok");
    fails += am_test_check(st.boot_ok && !repaired, "boot ok flag");
    fails += am_test_check(st.uid_crc ==
                               rm_crc16_calc(k_uid, 12u, 0x1862u),
                           "boot uid crc computed");

    boot_defaults(&mock, false);
    mock.repair_ok = true;
    fails += am_test_check(am_selftest_boot_check(&st, k_uid, &repaired) ==
                               RM_OK,
                           "boot repair ok");
    fails += am_test_check(repaired && (mock.repair_calls == 1u),
                           "repair attempted once");

    mock.repair_ok = false;
    fails += am_test_check(am_selftest_boot_check(&st, k_uid, &repaired) ==
                               RM_ERR_CRC,
                           "boot magic failure");
    fails += am_test_check(!st.boot_ok, "boot failure flag");

    mock.boot_readable = false;
    fails += am_test_check(am_selftest_boot_check(&st, k_uid, &repaired) ==
                               RM_ERR_IO,
                           "boot meta read failure");
    return fails;
}

static int test_selftest_adc_and_faults(void)
{
    static mock_t mock;
    static am_params_t params;
    static am_telemetry_t tel;
    static uint16_t samples[4u * 512u];
    am_hal_t hal;
    am_selftest_t st;
    uint16_t means[4];
    int fails = 0;
    size_t i;

    memset(&mock, 0, sizeof(mock));
    mock_hal(&hal, &mock);
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "adc params init");
    fails += am_test_check(am_telemetry_init(&tel, &hal, &params, mock_tx,
                                              &mock, k_uid) == RM_OK,
                           "adc telemetry init");
    fails += am_test_check(am_selftest_init(&st, &hal, &tel) == RM_OK,
                           "adc selftest init");

    for (i = 0u; i < (4u * 512u); ++i) {
        samples[i] = 1000u;
    }
    fails += am_test_check(am_selftest_adc_selfsample(samples, 512u, means) ==
                               RM_OK,
                           "adc self-sample ok");
    fails += am_test_check((means[0] == 1000u) && (means[3] == 1000u),
                           "adc means");
    fails += am_test_check(am_selftest_adc_selfsample(NULL, 512u, means) ==
                               RM_ERR_PARAM,
                           "adc rejects null");
    fails += am_test_check(am_selftest_adc_selfsample(samples, 0u, means) ==
                               RM_ERR_LEN,
                           "adc rejects zero length");

    memset(samples, 0, sizeof(samples));
    fails += am_test_check(am_selftest_adc_selfsample(samples, 512u, means) ==
                               RM_ERR_HW,
                           "adc rejects dead signal");

    am_selftest_hardfault(&st);
    fails += am_test_check(mock.fault, "hardfault drives fault pin");

    am_selftest_can_sce(&st);
    fails += am_test_check(mock.can_count >= 1u, "can sce reported");
    fails += am_test_check(mock.can_id[mock.can_count - 1u] ==
                               AM_CAN_ID_ATTACK,
                           "can sce reports 0x150");
    fails += am_test_check(mock.can_len[mock.can_count - 1u] == 0u,
                           "can sce zero-length 0x150");

    fails += am_test_check(am_selftest_report_error(&st, 0x42u, NULL, 0u) ==
                               RM_OK,
                           "0x1101 queue via selftest");
    fails += am_test_check(am_telemetry_tick(&tel, mock.now) == RM_OK,
                           "0x1101 flush");
    fails += am_test_check(mock.tx_cmd[mock.tx_count - 1u] ==
                               AM_CAN_ID_ERROR_REPORT,
                           "selftest error 0x1101");
    fails += am_test_check(mock.tx_data[mock.tx_count - 1u][0] == 0x42u,
                           "selftest error code");
    return fails;
}

AM_TEST_CASE(test_telemetry_raw_and_scheduling);
AM_TEST_CASE(test_telemetry_uid_and_status);
AM_TEST_CASE(test_telemetry_errors_and_led);
AM_TEST_CASE(test_selftest_boot);
AM_TEST_CASE(test_selftest_adc_and_faults);
