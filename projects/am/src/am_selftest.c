#include "am/am_selftest.h"

#include <string.h>

#include "am/am_fft.h"
#include "rm/core/endian.h"
#include "rm/crypto/crc.h"

rm_err_t am_selftest_init(am_selftest_t *st, const am_hal_t *hal,
                          am_telemetry_t *telemetry)
{
    if (st == NULL) {
        return RM_ERR_PARAM;
    }
    memset(st, 0, sizeof(*st));
    st->hal = hal;
    st->telemetry = telemetry;
    return RM_OK;
}

rm_err_t am_selftest_boot_check(am_selftest_t *st,
                                const uint8_t uid[AM_PARAMS_UID_SIZE],
                                bool *repaired)
{
    uint8_t meta[AM_SELFTEST_BOOT_META_SIZE];
    uint32_t magic;
    rm_err_t err;

    if (st == NULL) {
        return RM_ERR_PARAM;
    }
    if (repaired != NULL) {
        *repaired = false;
    }
    st->boot_checked = true;
    st->boot_ok = false;

    if ((st->hal == NULL) || (st->hal->flash_read_page == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    memset(meta, 0, sizeof(meta));
    err = st->hal->flash_read_page(st->hal->ctx, AM_FLASH_PAGE_BOOT_META,
                                   0u, meta, sizeof(meta));
    if (err != RM_OK) {
        return err;
    }

    /* The original computes the UID CRC16 with seed 0x1862 but never uses the
     * result; keep it observable for differential tests. */
    st->uid_crc = (uid != NULL)
                      ? rm_crc16_calc(uid, AM_PARAMS_UID_SIZE,
                                      (uint16_t)AM_SELFTEST_UID_CRC_SEED)
                      : 0u;

    magic = rm_get_le32(&meta[AM_SELFTEST_BOOT_MAGIC_OFFSET]);
    if (magic == AM_PARAMS_BOOT_MAGIC) {
        st->boot_ok = true;
        return RM_OK;
    }

    if ((st->hal->option_byte_repair != NULL) &&
        (st->hal->option_byte_repair(st->hal->ctx) == RM_OK)) {
        st->boot_ok = true;
        if (repaired != NULL) {
            *repaired = true;
        }
        return RM_OK;
    }
    return RM_ERR_CRC;
}

rm_err_t am_selftest_adc_selfsample(const uint16_t *samples,
                                    size_t samples_per_ch,
                                    uint16_t means[4])
{
    uint32_t sum[4] = {0u, 0u, 0u, 0u};
    uint32_t total = 0u;
    uint8_t ch;
    size_t i;

    if ((samples == NULL) || (means == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((samples_per_ch == 0u) || (samples_per_ch > AM_FFT_MAX_SIZE)) {
        return RM_ERR_LEN;
    }

    for (ch = 0u; ch < 4u; ++ch) {
        const uint16_t *src = samples + ((size_t)ch * samples_per_ch);
        for (i = 0u; i < samples_per_ch; ++i) {
            sum[ch] += src[i];
        }
        means[ch] = (uint16_t)(sum[ch] / (uint32_t)samples_per_ch);
        total += means[ch];
    }

    for (ch = 0u; ch < 4u; ++ch) {
        if (means[ch] > 4095u) {
            return RM_ERR_HW;
        }
    }
    /* Reject a dead front end: the original calibration only succeeds when
     * the averaged signal exceeds about 10 counts. */
    if ((total / 4u) <= AM_SELFTEST_MIN_MEAN) {
        return RM_ERR_HW;
    }
    return RM_OK;
}

rm_err_t am_selftest_report_error(am_selftest_t *st, uint8_t code,
                                  const uint8_t *detail, size_t len)
{
    uint8_t payload[AM_TELEMETRY_ERROR_MAX];
    size_t copy = len;

    if (st == NULL) {
        return RM_ERR_PARAM;
    }
    if ((st->telemetry == NULL) || ((detail == NULL) && (len != 0u))) {
        return RM_ERR_STATE;
    }
    if (copy > (sizeof(payload) - 1u)) {
        copy = sizeof(payload) - 1u;
    }
    payload[0] = code;
    if (copy > 0u) {
        memcpy(&payload[1], detail, copy);
    }
    return am_telemetry_send_error(st->telemetry, payload, copy + 1u, 0u);
}

void am_selftest_hardfault(am_selftest_t *st)
{
    if ((st != NULL) && (st->hal != NULL) &&
        (st->hal->fault_indicate != NULL)) {
        st->hal->fault_indicate(st->hal->ctx, true);
    }
}

void am_selftest_can_sce(am_selftest_t *st)
{
    if ((st != NULL) && (st->telemetry != NULL)) {
        /* Original CAN1_SCE handler calls armor state set (1, 1). */
        (void)am_telemetry_report_attack(st->telemetry, 1u, 1u);
    }
}
