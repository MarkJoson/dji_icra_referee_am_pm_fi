#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_rfid.h"
#include "rm/crypto/crc.h"

#define FAKE_SEQ_MAX 24u
#define FAKE_STREAM_MAX 512u
#define FAKE_CMD_MAX 16u

typedef struct {
    fi_hal_t hal;
    uint8_t regs[32];
    uint8_t seq[FAKE_SEQ_MAX];
    size_t seq_len;
    size_t seq_idx;
    uint8_t burst[FI_RFID_RESPONSE_MAX];
    size_t burst_len;
    uint8_t cmd_log[FAKE_CMD_MAX];
    size_t cmd_count;
    uint8_t streams[FAKE_STREAM_MAX];
    size_t stream_len;
    size_t stream_count;
    uint32_t now;
    uint32_t delayed;
    unsigned cs_asserts;
} fake_t;

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

static rm_err_t fake_spi(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    fake_t *f = (fake_t *)ctx;

    if ((tx == NULL) || (len == 0u)) {
        return RM_ERR_PARAM;
    }

    if ((len == 1u) && ((tx[0] & 0x80u) != 0u)) {
        if (f->cmd_count < FAKE_CMD_MAX) {
            f->cmd_log[f->cmd_count] = tx[0];
            f->cmd_count++;
        }
        if (rx != NULL) {
            rx[0] = 0u;
        }
        return RM_OK;
    }

    if ((len >= 2u) && ((tx[0] & 0x60u) == 0x60u)) {
        size_t n = len - 1u;
        if (n > f->burst_len) {
            n = f->burst_len;
        }
        if (rx != NULL) {
            rx[0] = 0u;
            memcpy(&rx[1], f->burst, n);
        }
        return RM_OK;
    }

    if (len == 2u) {
        uint8_t reg = (uint8_t)(tx[0] & 0x1Fu);
        if ((tx[0] & 0x40u) != 0u) {
            uint8_t value = f->regs[reg];
            if ((reg == 1u) && (f->seq_idx < f->seq_len)) {
                value = f->seq[f->seq_idx];
                f->seq_idx++;
            }
            if (rx != NULL) {
                rx[0] = 0u;
                rx[1] = value;
            }
        } else {
            f->regs[reg] = tx[1];
            if (rx != NULL) {
                rx[0] = 0u;
                rx[1] = 0u;
            }
        }
        return RM_OK;
    }

    f->stream_count++;
    if ((f->stream_len + len) <= FAKE_STREAM_MAX) {
        memcpy(&f->streams[f->stream_len], tx, len);
        f->stream_len += len;
    }
    if (rx != NULL) {
        memset(rx, 0, len);
    }
    return RM_OK;
}

static void fake_cs_assert(void *ctx)
{
    fake_t *f = (fake_t *)ctx;
    f->cs_asserts++;
}

static void fake_delay(void *ctx, uint32_t ms)
{
    fake_t *f = (fake_t *)ctx;
    f->now += ms;
    f->delayed += ms;
}

static uint32_t fake_now(void *ctx)
{
    return ((fake_t *)ctx)->now;
}

static void fake_reset(void *ctx, bool asserted)
{
    (void)ctx;
    (void)asserted;
}

static void fake_init(fake_t *f)
{
    memset(f, 0, sizeof(*f));
    f->hal.ctx = f;
    f->hal.spi_transfer = fake_spi;
    f->hal.spi_cs_assert = fake_cs_assert;
    f->hal.spi_cs_release = NULL;
    f->hal.rfid_reset = fake_reset;
    f->hal.delay_ms = fake_delay;
    f->hal.now_ms = fake_now;
}

static void fake_seq(fake_t *f, const uint8_t *seq, size_t len)
{
    memcpy(f->seq, seq, len);
    f->seq_len = len;
    f->seq_idx = 0u;
}

static void test_chip_init(void)
{
    fake_t f;
    fi_rfid_default_ops_t def;
    fi_rfid_t rfid;
    static const uint8_t seq[] = {2u};
    rm_err_t err;

    fake_init(&f);
    fake_seq(&f, seq, sizeof(seq));
    fi_rfid_default_ops_init(&def, &f.hal);

    err = fi_rfid_init(&rfid, &f.hal, &def.ops);
    check(err == RM_OK, "chip init succeeds");
    check(rfid.ready, "chip ready");
    check(f.cmd_count == 2u, "two init commands");
    check(f.cmd_log[0] == 0x83u, "command 3 wire byte");
    check(f.cmd_log[1] == 0x80u, "command 0 wire byte");
    check(f.regs[0x09] == 0x31u, "reg 9 = 0x31");
    check(f.regs[0x0D] == 0xDFu, "reg 0x0D |= 0xDF");
    check(f.regs[0x00] == 0x31u, "reg 0 = 0x31");
    check(f.regs[0x0B] == 0x07u, "reg 0x0B = 7");
    check(f.regs[0x14] == 0x03u, "reg 0x14 = 3");
    check(f.delayed == 20u, "init delays 4+5+10+1 ms");
}

static void test_read_uid(void)
{
    fake_t f;
    fi_rfid_default_ops_t def;
    fi_rfid_t rfid;
    static const uint8_t seq[] = {2u, 0x40u};
    static const uint8_t uid[FI_RFID_UID_LEN] = {0x10u, 0x20u, 0x30u, 0x40u,
                                                 0x50u, 0x60u, 0x70u, 0x80u};
    uint8_t out[FI_RFID_UID_LEN] = {0};
    rm_err_t err;

    fake_init(&f);
    fake_seq(&f, seq, sizeof(seq));
    fi_rfid_default_ops_init(&def, &f.hal);
    check(fi_rfid_init(&rfid, &f.hal, &def.ops) == RM_OK, "read init");
    check(fi_rfid_uid_table_put(&rfid, 2u, uid) == RM_OK, "seed uid slot");

    f.burst[0] = 0u; /* front-end status/length byte */
    memcpy(&f.burst[1], uid, sizeof(uid));
    f.burst_len = 10u;      /* status byte + 8-byte UID + trailer */
    f.regs[0x1C] = 10u;
    f.stream_len = 0u;
    f.stream_count = 0u;

    err = fi_rfid_read_uid(&rfid, 2u, out);
    check(err == RM_OK, "read UID succeeds");
    check(memcmp(out, uid, FI_RFID_UID_LEN) == 0, "read UID bytes");
    check(f.stream_count == 1u, "one read command stream");
    check(f.stream_len == 17u, "read stream length (slot 2)");
    check(f.streams[0] == 0x8Fu && f.streams[1] == 0x91u &&
              f.streams[2] == 0x3Du && f.streams[3] == 0x00u &&
              f.streams[4] == 0xC0u && f.streams[5] == 0x22u &&
              f.streams[6] == 0x23u,
          "read stream prefix 8F 91 3D 00 C0 22 23");
    check(memcmp(&f.streams[7], uid, FI_RFID_UID_LEN) == 0,
          "read stream carries UID");
    check(f.streams[15] == 0x00u, "read stream ctx byte");
    check(f.streams[16] == 0x01u, "read stream two-block selector");
}

static void test_write_retry(void)
{
    fake_t f;
    fi_rfid_default_ops_t def;
    fi_rfid_t rfid;
    static const uint8_t seq[] = {2u, 0x01u, 0x01u, 0x40u};
    static const uint8_t uid[FI_RFID_UID_LEN] = {1u, 2u, 3u, 4u,
                                                 5u, 6u, 7u, 0x99u};
    static const uint8_t data[4] = {0xAAu, 0xBBu, 0xCCu, 0xDDu};
    uint32_t before;
    rm_err_t err;

    fake_init(&f);
    fake_seq(&f, seq, sizeof(seq));
    fi_rfid_default_ops_init(&def, &f.hal);
    check(fi_rfid_init(&rfid, &f.hal, &def.ops) == RM_OK, "write init");
    check(fi_rfid_uid_table_put(&rfid, 0u, uid) == RM_OK, "seed write slot");

    f.burst[0] = 0u;
    f.burst_len = 1u;
    f.regs[0x1C] = 1u;
    f.stream_len = 0u;
    f.stream_count = 0u;
    before = f.delayed;

    err = fi_rfid_write_block(&rfid, 0u, 1u, data);
    check(err == RM_OK, "write succeeds after two retries");
    check(f.stream_count == 3u, "three write attempts");
    check((f.delayed - before) == 100u, "2 x 50 ms retry delay");
    check(f.stream_len == 60u, "three 20-byte write streams");
    check(f.streams[0] == 0x8Fu && f.streams[1] == 0x91u &&
              f.streams[2] == 0x3Du && f.streams[3] == 0x00u &&
              f.streams[4] == 0xF0u && f.streams[5] == 0x62u &&
              f.streams[6] == 0x21u,
          "write stream prefix 8F 91 3D 00 F0 62 21");
    check(memcmp(&f.streams[7], uid, FI_RFID_UID_LEN) == 0,
          "write stream carries UID");
    check(f.streams[15] == 1u, "write stream half");
    check(memcmp(&f.streams[16], data, 4u) == 0, "write stream data");
}

static void test_write_exhausted(void)
{
    fake_t f;
    fi_rfid_default_ops_t def;
    fi_rfid_t rfid;
    uint8_t seq[1u + FI_RFID_WRITE_ATTEMPTS];
    static const uint8_t uid[FI_RFID_UID_LEN] = {0};
    static const uint8_t data[4] = {0};
    size_t i;
    uint32_t before;

    fake_init(&f);
    seq[0] = 2u;
    for (i = 0u; i < FI_RFID_WRITE_ATTEMPTS; ++i) {
        seq[1u + i] = 0x01u;
    }
    fake_seq(&f, seq, sizeof(seq));
    fi_rfid_default_ops_init(&def, &f.hal);
    check(fi_rfid_init(&rfid, &f.hal, &def.ops) == RM_OK, "exhaust init");
    check(fi_rfid_uid_table_put(&rfid, 0u, uid) == RM_OK, "exhaust slot");

    f.burst[0] = 0u;
    f.burst_len = 1u;
    f.regs[0x1C] = 1u;
    f.stream_count = 0u;
    before = f.delayed;

    check(fi_rfid_write_block(&rfid, 0u, 0u, data) == RM_ERR_TIMEOUT,
          "write exhausts retries");
    check(f.stream_count == FI_RFID_WRITE_ATTEMPTS, "16 attempts");
    check((f.delayed - before) ==
              ((FI_RFID_WRITE_ATTEMPTS - 1u) * FI_RFID_WRITE_RETRY_MS),
          "15 x 50 ms retry delay");
}

static void test_uid_crc_and_record(void)
{
    uint8_t record[FI_RFID_UID_LEN] = {1u, 2u, 3u, 4u, 5u, 6u, 0u, 0u};

    rm_crc16_append(record, FI_RFID_UID_LEN);
    check(fi_rfid_uid_crc_valid(record), "record CRC16 valid");
    record[6] ^= 0x01u;
    check(!fi_rfid_uid_crc_valid(record), "record CRC16 rejected");
}

int main(void)
{
    test_chip_init();
    test_read_uid();
    test_write_retry();
    test_write_exhausted();
    test_uid_crc_and_record();

    printf("fi_rfid: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
