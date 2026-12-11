#include "fi/fi_rfid.h"

#include <string.h>

#include "fi_rfid_constants.h"
#include "rm/crypto/crc.h"

#define RFID_STREAM_MAX 24u
#define RFID_XFER_MAX (FI_RFID_RESPONSE_MAX + 1u)

/* Exact reference inventory stream from 08004ED4/08005124 (slot 0, mode 2).
 * The bytes wrap an ISO/IEC 15693 Inventory command in the front-end's SPI
 * framing; see fi_rfid_constants.h for the flag and sub-command meanings. */
static const uint8_t rfid_inventory_sequence[] = {
    (RFID_CMD_EXECUTE | RFID_EXECUTE_SUBOP), /* 0x8F: execute command stream */
    RFID_REG_COMMAND,                        /* 0x91: command register select */
    RFID_INVENTORY_FLAGS_DEFAULT,            /* 0x3D: Inventory flags */
    RFID_AFI_ALL,                            /* 0x00: AFI = all families */
    RFID_SUBCMD_INVENTORY,                   /* 0x30: Inventory sub-command */
    RFID_INVENTORY_MASK_LEN,                 /* 0x06: mask length in bits */
    RFID_INVENTORY_MASK_BYTE0,               /* 0x01: mask value, byte 0 */
    RFID_INVENTORY_MASK_BYTE1,               /* 0x00: mask value, byte 1 */
};

static rm_err_t def_xfer(fi_rfid_default_ops_t *def, const uint8_t *tx,
                         uint8_t *rx, size_t len)
{
    const fi_hal_t *hal = def->hal;
    rm_err_t err;

    if ((hal == NULL) || (hal->spi_transfer == NULL)) {
        return RM_ERR_PARAM;
    }
    fi_hal_cs_assert(hal);
    err = hal->spi_transfer(hal->ctx, tx, rx, len);
    fi_hal_cs_release(hal);
    return err;
}

static rm_err_t def_reset(void *ctx)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;

    if ((def == NULL) || (def->hal == NULL)) {
        return RM_ERR_PARAM;
    }

    /* Reference 08005318: CS high, reset low 4 ms, reset high 5 ms. */
    fi_hal_cs_release(def->hal);
    fi_hal_rfid_reset(def->hal, true);
    fi_hal_delay_ms(def->hal, 4u);
    fi_hal_rfid_reset(def->hal, false);
    fi_hal_delay_ms(def->hal, 5u);
    return RM_OK;
}

static rm_err_t def_read_reg(void *ctx, uint8_t reg, uint8_t *value)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;
    uint8_t tx[2];
    uint8_t rx[2] = {0u, 0u};
    rm_err_t err;

    if ((def == NULL) || (value == NULL)) {
        return RM_ERR_PARAM;
    }
    tx[0] = (uint8_t)(RFID_CMD_READ_REG | (reg & RFID_REG_ADDR_MASK));
    tx[1] = 0x00u;
    err = def_xfer(def, tx, rx, sizeof(tx));
    if (err == RM_OK) {
        *value = rx[1];
    }
    return err;
}

static rm_err_t def_write_reg(void *ctx, uint8_t reg, uint8_t value)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;
    uint8_t tx[2];
    uint8_t rx[2] = {0u, 0u};

    if (def == NULL) {
        return RM_ERR_PARAM;
    }
    tx[0] = (uint8_t)(reg & RFID_REG_ADDR_MASK);
    tx[1] = value;
    return def_xfer(def, tx, rx, sizeof(tx));
}

static rm_err_t def_burst_read(void *ctx, uint8_t reg, uint8_t *dst,
                               size_t len)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;
    uint8_t tx[RFID_XFER_MAX];
    uint8_t rx[RFID_XFER_MAX];
    rm_err_t err;
    size_t i;

    if ((def == NULL) || (dst == NULL) || (len > FI_RFID_RESPONSE_MAX)) {
        return RM_ERR_PARAM;
    }

    tx[0] = (uint8_t)(RFID_CMD_BURST_READ | (reg & RFID_REG_ADDR_MASK));
    tx[1] = 0x00u;
    for (i = 0u; i < len; ++i) {
        tx[i + 1u] = 0x00u;
    }
    memset(rx, 0, sizeof(rx));
    err = def_xfer(def, tx, rx, len + 1u);
    if (err == RM_OK) {
        memcpy(dst, &rx[1], len);
    }
    return err;
}

static rm_err_t def_command(void *ctx, uint8_t cmd)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;
    uint8_t tx[1];
    uint8_t rx[1] = {0u};

    if (def == NULL) {
        return RM_ERR_PARAM;
    }
    tx[0] = (uint8_t)(RFID_CMD_EXECUTE | (cmd & RFID_REG_ADDR_MASK));
    return def_xfer(def, tx, rx, sizeof(tx));
}

static rm_err_t def_send_stream(void *ctx, const uint8_t *buf, size_t len)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;

    if ((def == NULL) || (buf == NULL) || (len == 0u)) {
        return RM_ERR_PARAM;
    }
    return def_xfer(def, buf, NULL, len);
}

static rm_err_t def_wait_status(void *ctx, uint32_t timeout_ms,
                                uint8_t *status)
{
    fi_rfid_default_ops_t *def = (fi_rfid_default_ops_t *)ctx;
    uint32_t tries;
    uint32_t i;
    rm_err_t err;

    if ((def == NULL) || (status == NULL) || (def->ops.read_reg == NULL)) {
        return RM_ERR_PARAM;
    }

    tries = (timeout_ms == 0u) ? 1u : timeout_ms;
    for (i = 0u; i < tries; ++i) {
        uint8_t value = 0u;
        err = def->ops.read_reg(def->ops.ctx, RFID_REG_STATUS, &value);
        if (err != RM_OK) {
            return err;
        }
        if ((value & (FI_RFID_STATUS_DONE | FI_RFID_STATUS_RESPONSE |
                      FI_RFID_STATUS_COLLISION | FI_RFID_STATUS_ERROR)) !=
            0u) {
            *status = value;
            return RM_OK;
        }
        fi_hal_delay_ms(def->hal, 1u);
    }
    return RM_ERR_TIMEOUT;
}

void fi_rfid_default_ops_init(fi_rfid_default_ops_t *ops,
                              const fi_hal_t *hal)
{
    if (ops == NULL) {
        return;
    }
    memset(ops, 0, sizeof(*ops));
    ops->hal = hal;
    ops->ops.ctx = ops;
    ops->ops.reset = def_reset;
    ops->ops.read_reg = def_read_reg;
    ops->ops.write_reg = def_write_reg;
    ops->ops.burst_read = def_burst_read;
    ops->ops.command = def_command;
    ops->ops.send_stream = def_send_stream;
    ops->ops.wait_status = def_wait_status;
}

static rm_err_t rfid_read_reg(const fi_rfid_t *rfid, uint8_t reg,
                              uint8_t *value)
{
    if ((rfid == NULL) || (rfid->ops == NULL) ||
        (rfid->ops->read_reg == NULL)) {
        return RM_ERR_PARAM;
    }
    return rfid->ops->read_reg(rfid->ops->ctx, reg, value);
}

static rm_err_t rfid_write_reg(const fi_rfid_t *rfid, uint8_t reg,
                               uint8_t value)
{
    if ((rfid == NULL) || (rfid->ops == NULL) ||
        (rfid->ops->write_reg == NULL)) {
        return RM_ERR_PARAM;
    }
    return rfid->ops->write_reg(rfid->ops->ctx, reg, value);
}

static rm_err_t rfid_burst_read(const fi_rfid_t *rfid, uint8_t reg,
                                uint8_t *dst, size_t len)
{
    if ((rfid == NULL) || (rfid->ops == NULL) ||
        (rfid->ops->burst_read == NULL)) {
        return RM_ERR_PARAM;
    }
    return rfid->ops->burst_read(rfid->ops->ctx, reg, dst, len);
}

static rm_err_t rfid_send_stream(const fi_rfid_t *rfid, const uint8_t *buf,
                                 size_t len)
{
    if ((rfid == NULL) || (rfid->ops == NULL) ||
        (rfid->ops->send_stream == NULL)) {
        return RM_ERR_PARAM;
    }
    return rfid->ops->send_stream(rfid->ops->ctx, buf, len);
}

static rm_err_t rfid_wait_status(const fi_rfid_t *rfid, uint32_t timeout_ms,
                                 uint8_t *status)
{
    if ((rfid == NULL) || (rfid->ops == NULL) ||
        (rfid->ops->wait_status == NULL)) {
        return RM_ERR_PARAM;
    }
    return rfid->ops->wait_status(rfid->ops->ctx, timeout_ms, status);
}

rm_err_t fi_rfid_init(fi_rfid_t *rfid, const fi_hal_t *hal,
                      const fi_rfid_chip_ops_t *ops)
{
    rm_err_t err;

    if ((rfid == NULL) || (ops == NULL)) {
        return RM_ERR_PARAM;
    }

    memset(rfid, 0, sizeof(*rfid));
    rfid->hal = hal;
    rfid->ops = ops;
    err = fi_rfid_chip_init(rfid);
    rfid->init_scheduled = true;
    rfid->next_init_ms = fi_hal_now_ms(hal) + FI_RFID_REINIT_PERIOD_MS;
    return err;
}

rm_err_t fi_rfid_chip_init(fi_rfid_t *rfid)
{
    rm_err_t err;
    uint8_t value;
    uint32_t i;

    if ((rfid == NULL) || (rfid->ops == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((rfid->ops->read_reg == NULL) || (rfid->ops->write_reg == NULL) ||
        (rfid->ops->command == NULL)) {
        return RM_ERR_PARAM;
    }
    /* Any re-initialization must drop readiness until the whole sequence
     * succeeds, otherwise a failed retry keeps inventorying on stale state. */
    rfid->ready = false;

    if (rfid->ops->reset != NULL) {
        err = rfid->ops->reset(rfid->ops->ctx);
        if (err != RM_OK) {
            return err;
        }
    }

    /* Reference 08005318: command 3, command 0, 10 ms settle. */
    err = rfid->ops->command(rfid->ops->ctx, FI_RFID_CMD_RESET);
    if (err != RM_OK) {
        return err;
    }
    err = rfid->ops->command(rfid->ops->ctx, FI_RFID_CMD_START);
    if (err != RM_OK) {
        return err;
    }
    fi_hal_delay_ms(rfid->hal, 10u);

    /* Clear the pending IRQ flags register while non-zero (bounded). */
    for (i = 0u; i < 16u; ++i) {
        err = rfid_read_reg(rfid, RFID_REG_IRQ_FLAGS, &value);
        if (err != RM_OK) {
            return err;
        }
        if (value == 0u) {
            break;
        }
        err = rfid_write_reg(rfid, RFID_REG_IRQ_FLAGS, RFID_REG_CLEAR_VALUE);
        if (err != RM_OK) {
            return err;
        }
    }

    err = rfid_write_reg(rfid, RFID_REG_PROTOCOL,
                         RFID_PROTOCOL_CONFIG_VALUE);
    if (err != RM_OK) {
        return err;
    }

    err = rfid_read_reg(rfid, RFID_REG_TX_CONFIG, &value);
    if (err != RM_OK) {
        return err;
    }
    err = rfid_write_reg(rfid, RFID_REG_TX_CONFIG,
                         (uint8_t)(value | RFID_TX_ENABLE_MASK));
    if (err != RM_OK) {
        return err;
    }

    err = rfid_write_reg(rfid, RFID_REG_CONFIG, RFID_CONFIG_VALUE);
    if (err != RM_OK) {
        return err;
    }
    fi_hal_delay_ms(rfid->hal, 1u);

    err = rfid_write_reg(rfid, RFID_REG_AUX_CONFIG, RFID_AUX_CONFIG_VALUE);
    if (err != RM_OK) {
        return err;
    }
    err = rfid_write_reg(rfid, RFID_REG_RF_CONFIG, RFID_RF_CONFIG_VALUE);
    if (err != RM_OK) {
        return err;
    }

    /* Readiness poll: the status register must read 2; otherwise clear it and
     * retry (bounded). */
    for (i = 0u; i < 16u; ++i) {
        err = rfid_read_reg(rfid, RFID_REG_STATUS, &value);
        if (err != RM_OK) {
            return err;
        }
        if (value == RFID_STATUS_READY) {
            rfid->ready = true;
            return RM_OK;
        }
        err = rfid_write_reg(rfid, RFID_REG_STATUS, RFID_REG_CLEAR_VALUE);
        if (err != RM_OK) {
            return err;
        }
    }
    rfid->ready = false;
    return RM_ERR_TIMEOUT;
}

/* The inventory response describes the cards currently in the field, so the
 * slot table is rebuilt rather than appended; a replaced card must not keep
 * its old slot ahead of a newly presented one. */
static void rfid_table_replace_begin(fi_rfid_t *rfid)
{
    rfid->uid_count = 0u;
}

static void rfid_table_put(fi_rfid_t *rfid, const uint8_t uid[FI_RFID_UID_LEN])
{
    if (rfid->uid_count < (uint8_t)FI_RFID_UID_SLOTS) {
        memcpy(rfid->uid_table[rfid->uid_count], uid, FI_RFID_UID_LEN);
        rfid->uid_count++;
    }
}

static void rfid_polled_add(fi_rfid_t *rfid,
                            const uint8_t uid[FI_RFID_UID_LEN])
{
    uint8_t i;

    if (rfid->polled_count >= 4u) {
        return;
    }
    for (i = 0u; i < rfid->polled_count; ++i) {
        if (memcmp(rfid->polled[i], uid, FI_RFID_UID_LEN) == 0) {
            return;
        }
    }
    memcpy(rfid->polled[rfid->polled_count], uid, FI_RFID_UID_LEN);
    rfid->polled_count++;
}

/*
 * Inventory response assumption (chip model is [OPEN] in reports/FI_report.md):
 *   payload[0] = status, payload[1] = new-UID count, entries from payload[2].
 * A 10-byte payload without a count byte is treated as one 8-byte UID.
 */
static void rfid_parse_inventory(fi_rfid_t *rfid, const uint8_t *buf,
                                 uint8_t count)
{
    size_t entries;
    size_t offset;
    size_t i;

    if (count >= 10u) {
        entries = buf[1];
        offset = 2u;
        if (entries == 0u) {
            /* The chip explicitly reports "no cards": clear the stale
             * table instead of leaving old slots addressable. */
            rfid_table_replace_begin(rfid);
            return;
        }
    } else if (count >= 8u) {
        entries = 1u;
        offset = 0u;
    } else {
        /* A short status+count=0 response also means the field is empty. */
        rfid_table_replace_begin(rfid);
        return;
    }

    if (entries > ((size_t)count - offset) / FI_RFID_UID_LEN) {
        entries = ((size_t)count - offset) / FI_RFID_UID_LEN;
    }
    rfid_table_replace_begin(rfid);
    for (i = 0u; i < entries; ++i) {
        const uint8_t *uid = &buf[offset + (i * FI_RFID_UID_LEN)];
        rfid_table_put(rfid, uid);
        rfid_polled_add(rfid, uid);
    }
}

static rm_err_t rfid_poll_inventory(fi_rfid_t *rfid)
{
    uint8_t status = 0u;
    uint8_t count;
    uint8_t buf[FI_RFID_RESPONSE_MAX];
    rm_err_t err;
    uint32_t attempt;

    rfid->polled_count = 0u;

    for (attempt = 0u; attempt < FI_RFID_READ_ATTEMPTS; ++attempt) {
        err = rfid_send_stream(rfid, rfid_inventory_sequence,
                               sizeof(rfid_inventory_sequence));
        if (err != RM_OK) {
            return err;
        }
        err = rfid_wait_status(rfid, FI_RFID_POLL_PERIOD_MS, &status);
        if ((err == RM_OK) && ((status & FI_RFID_STATUS_RESPONSE) != 0u)) {
            err = rfid_read_reg(rfid, RFID_REG_RESPONSE_COUNT, &count);
            if (err != RM_OK) {
                return err;
            }
            count &= RFID_COUNT_MASK;
            if (count > FI_RFID_RESPONSE_MAX) {
                count = FI_RFID_RESPONSE_MAX;
            }
            if (count == 0u) {
                rfid_table_replace_begin(rfid);
                return RM_OK;
            }
            err = rfid_burst_read(rfid, RFID_REG_RESPONSE_FIFO, buf, count);
            if (err != RM_OK) {
                return err;
            }
            rfid_parse_inventory(rfid, buf, count);
            return RM_OK;
        }
        if ((err != RM_OK) && (err != RM_ERR_TIMEOUT)) {
            return err;
        }
        if (attempt + 1u < FI_RFID_READ_ATTEMPTS) {
            fi_hal_delay_ms(rfid->hal, 1u);
        }
    }
    return RM_ERR_TIMEOUT;
}

rm_err_t fi_rfid_tick(fi_rfid_t *rfid, uint32_t now_ms)
{
    rm_err_t err;

    if (rfid == NULL) {
        return RM_ERR_PARAM;
    }

    if (!rfid->ready) {
        if (rfid->init_scheduled &&
            ((int32_t)(now_ms - rfid->next_init_ms) < 0)) {
            return RM_OK;
        }
        err = fi_rfid_chip_init(rfid);
        rfid->init_scheduled = true;
        rfid->next_init_ms = now_ms + FI_RFID_REINIT_PERIOD_MS;
        if (err != RM_OK) {
            return err;
        }
        rfid->irq_seen = true;
        rfid->last_irq_ms = now_ms;
        rfid->last_poll_ms = now_ms;
        return RM_OK;
    }

    if ((uint32_t)(now_ms - rfid->last_irq_ms) >= FI_RFID_REINIT_PERIOD_MS) {
        err = fi_rfid_chip_init(rfid);
        rfid->last_irq_ms = now_ms;
        rfid->last_poll_ms = now_ms;
        return err;
    }

    if ((uint32_t)(now_ms - rfid->last_poll_ms) < FI_RFID_POLL_PERIOD_MS) {
        return RM_OK;
    }
    rfid->last_poll_ms = now_ms;
    return rfid_poll_inventory(rfid);
}

void fi_rfid_notify_irq(fi_rfid_t *rfid, uint32_t now_ms)
{
    if (rfid == NULL) {
        return;
    }
    rfid->irq_seen = true;
    rfid->last_irq_ms = now_ms;
}

size_t fi_rfid_take_polled(fi_rfid_t *rfid,
                           uint8_t out[][FI_RFID_UID_LEN], size_t max)
{
    size_t n;

    if ((rfid == NULL) || (out == NULL) || (max == 0u) ||
        (rfid->polled_count == 0u)) {
        return 0u;
    }

    n = rfid->polled_count;
    if (n > max) {
        n = max;
    }
    memcpy(out, rfid->polled, n * FI_RFID_UID_LEN);
    if (n < rfid->polled_count) {
        memmove(rfid->polled, &rfid->polled[n],
                ((size_t)rfid->polled_count - n) * FI_RFID_UID_LEN);
    }
    rfid->polled_count = (uint8_t)(rfid->polled_count - n);
    return n;
}

rm_err_t fi_rfid_uid_table_put(fi_rfid_t *rfid, uint8_t slot,
                               const uint8_t uid[FI_RFID_UID_LEN])
{
    if ((rfid == NULL) || (uid == NULL)) {
        return RM_ERR_PARAM;
    }
    if (slot >= (uint8_t)FI_RFID_UID_SLOTS) {
        return RM_ERR_PARAM;
    }
    memcpy(rfid->uid_table[slot], uid, FI_RFID_UID_LEN);
    if (slot >= rfid->uid_count) {
        rfid->uid_count = (uint8_t)(slot + 1u);
    }
    return RM_OK;
}

bool fi_rfid_uid_crc_valid(const uint8_t uid[FI_RFID_UID_LEN])
{
    return rm_crc16_verify(uid, FI_RFID_UID_LEN);
}

static size_t rfid_build_read_stream(const fi_rfid_t *rfid, uint8_t slot,
                                     uint8_t buf[RFID_STREAM_MAX])
{
    /* 8F 91 3D 00 C0 22 23 <8B UID> 00 01: the trailing 00 01 is the
     * fixed two-block read selector, not a slot index.  The UID bytes select
     * the physical card. */
    memset(buf, 0, RFID_STREAM_MAX);
    buf[0] = (RFID_CMD_EXECUTE | RFID_EXECUTE_SUBOP); /* 0x8F: execute */
    buf[1] = RFID_REG_COMMAND;                        /* 0x91: cmd register */
    buf[2] = RFID_INVENTORY_FLAGS_DEFAULT;            /* 0x3D: Inventory flags */
    buf[3] = RFID_AFI_ALL;                            /* 0x00: all families */
    buf[4] = RFID_CMD_WRITE_SINGLE_BLOCK;             /* 0xC0: single block */
    buf[5] = RFID_READ_BLOCK_SELECTOR_0;              /* 0x22 */
    buf[6] = RFID_READ_BLOCK_SELECTOR_1;              /* 0x23 */
    memcpy(&buf[7], rfid->uid_table[slot], FI_RFID_UID_LEN);
    buf[15] = RFID_READ_TWO_BLOCK_SELECTOR_0; /* fixed two-block selector */
    buf[16] = RFID_READ_TWO_BLOCK_SELECTOR_1;
    return 17u;
}

rm_err_t fi_rfid_read_uid(fi_rfid_t *rfid, uint8_t slot,
                          uint8_t out[FI_RFID_UID_LEN])
{
    uint8_t stream[RFID_STREAM_MAX];
    uint8_t status = 0u;
    uint8_t count;
    uint8_t buf[FI_RFID_RESPONSE_MAX];
    size_t len;
    rm_err_t err;
    uint32_t attempt;

    if ((rfid == NULL) || (out == NULL)) {
        return RM_ERR_PARAM;
    }
    if (slot >= rfid->uid_count) {
        return RM_ERR_NOT_FOUND;
    }

    len = rfid_build_read_stream(rfid, slot, stream);

    for (attempt = 0u; attempt < FI_RFID_READ_ATTEMPTS; ++attempt) {
        err = rfid_send_stream(rfid, stream, len);
        if (err != RM_OK) {
            return err;
        }
        err = rfid_wait_status(rfid, FI_RFID_WRITE_RETRY_MS, &status);
        if ((err == RM_OK) && ((status & FI_RFID_STATUS_RESPONSE) != 0u)) {
            err = rfid_read_reg(rfid, RFID_REG_RESPONSE_COUNT, &count);
            if (err != RM_OK) {
                return err;
            }
            count &= RFID_COUNT_MASK;
            if (count > FI_RFID_RESPONSE_MAX) {
                count = FI_RFID_RESPONSE_MAX;
            }
            if (count >= (FI_RFID_UID_LEN + 1u)) {
                err = rfid_burst_read(rfid, RFID_REG_RESPONSE_FIFO, buf,
                                      count);
                if (err != RM_OK) {
                    return err;
                }
                /* The burst starts with a front-end status/length byte; the
                 * reference copies the record from the following byte. */
                memcpy(out, &buf[1], FI_RFID_UID_LEN);
                return RM_OK;
            }
        }
        if ((err != RM_OK) && (err != RM_ERR_TIMEOUT)) {
            return err;
        }
        if (attempt + 1u < FI_RFID_READ_ATTEMPTS) {
            fi_hal_delay_ms(rfid->hal, 1u);
        }
    }
    return RM_ERR_TIMEOUT;
}

static size_t rfid_build_write_stream(const fi_rfid_t *rfid, uint8_t slot,
                                      uint8_t half, const uint8_t data[4],
                                      uint8_t buf[RFID_STREAM_MAX])
{
    /* 8F 91 3D 00 F0 62 21 <8B UID> <half> <4B data> (08005150). */
    memset(buf, 0, RFID_STREAM_MAX);
    buf[0] = (RFID_CMD_EXECUTE | RFID_EXECUTE_SUBOP); /* 0x8F: execute */
    buf[1] = RFID_REG_COMMAND;                        /* 0x91: cmd register */
    buf[2] = RFID_INVENTORY_FLAGS_DEFAULT;            /* 0x3D: Inventory flags */
    buf[3] = RFID_AFI_ALL;                            /* 0x00: all families */
    buf[4] = RFID_CMD_WRITE_MULTIPLE_BLOCKS;          /* 0xF0: multi-block */
    buf[5] = RFID_WRITE_BLOCK_START;                  /* 0x62: start block */
    buf[6] = RFID_WRITE_BLOCK_COUNT;                  /* 0x21: block count */
    memcpy(&buf[7], rfid->uid_table[slot], FI_RFID_UID_LEN);
    buf[15] = half;
    memcpy(&buf[16], data, 4u);
    return 20u;
}

rm_err_t fi_rfid_write_block(fi_rfid_t *rfid, uint8_t slot, uint8_t half,
                             const uint8_t data[4])
{
    uint8_t stream[RFID_STREAM_MAX];
    uint8_t status = 0u;
    uint8_t count;
    uint8_t buf[FI_RFID_RESPONSE_MAX];
    size_t len;
    rm_err_t err;
    uint32_t attempt;

    if ((rfid == NULL) || (data == NULL)) {
        return RM_ERR_PARAM;
    }
    if (half > 1u) {
        return RM_ERR_PARAM;
    }
    if (slot >= rfid->uid_count) {
        return RM_ERR_NOT_FOUND;
    }

    len = rfid_build_write_stream(rfid, slot, half, data, stream);

    for (attempt = 0u; attempt < FI_RFID_WRITE_ATTEMPTS; ++attempt) {
        err = rfid_send_stream(rfid, stream, len);
        if (err != RM_OK) {
            return err;
        }
        err = rfid_wait_status(rfid, FI_RFID_WRITE_RETRY_MS, &status);
        if ((err == RM_OK) && ((status & FI_RFID_STATUS_RESPONSE) != 0u)) {
            err = rfid_read_reg(rfid, RFID_REG_RESPONSE_COUNT, &count);
            if (err != RM_OK) {
                return err;
            }
            count &= RFID_COUNT_MASK;
            if (count > FI_RFID_RESPONSE_MAX) {
                count = FI_RFID_RESPONSE_MAX;
            }
            if (count >= 1u) {
                err = rfid_burst_read(rfid, RFID_REG_RESPONSE_FIFO, buf,
                                      count);
                if (err != RM_OK) {
                    return err;
                }
                if (buf[0] == 0u) {
                    return RM_OK;
                }
            }
        }
        if ((err != RM_OK) && (err != RM_ERR_TIMEOUT)) {
            return err;
        }
        if (attempt + 1u < FI_RFID_WRITE_ATTEMPTS) {
            fi_hal_delay_ms(rfid->hal, FI_RFID_WRITE_RETRY_MS);
        }
    }
    return RM_ERR_TIMEOUT;
}

rm_err_t fi_rfid_write_record(fi_rfid_t *rfid, uint8_t slot,
                              const uint8_t uid[FI_RFID_UID_LEN])
{
    uint8_t record[FI_RFID_UID_LEN];
    uint8_t readback[FI_RFID_UID_LEN];
    rm_err_t err;

    if ((rfid == NULL) || (uid == NULL)) {
        return RM_ERR_PARAM;
    }
    memcpy(record, uid, FI_RFID_UID_LEN);
    /* The record carries a CRC16 in its last two bytes; complete it when the
     * caller supplied payload bytes instead of a finished record. */
    if (!fi_rfid_uid_crc_valid(record)) {
        rm_crc16_append(record, FI_RFID_UID_LEN);
    }

    err = fi_rfid_write_block(rfid, slot, 0u, record);
    if (err != RM_OK) {
        return err;
    }
    err = fi_rfid_write_block(rfid, slot, 1u, &record[4]);
    if (err != RM_OK) {
        return err;
    }

    err = fi_rfid_read_uid(rfid, slot, readback);
    if (err != RM_OK) {
        return err;
    }
    if (memcmp(readback, record, FI_RFID_UID_LEN) != 0) {
        return RM_ERR_IO;
    }
    return RM_OK;
}
