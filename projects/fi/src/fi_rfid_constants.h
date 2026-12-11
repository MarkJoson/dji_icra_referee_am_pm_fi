#ifndef FI_RFID_CONSTANTS_H
#define FI_RFID_CONSTANTS_H

/*
 * Semantic names for the FI RFID front-end register/stream protocol.
 *
 * The front-end is an SPI device whose transport bytes carry an operation
 * code in bits [7:5] and a 5-bit register address in bits [4:0].  The longer
 * streams below wrap ISO/IEC 15693 commands (inventory / read / write) in
 * that transport framing.  Values and inferred meanings come from the vendor
 * reference streams documented in docs/HEX_MAGIC_ANALYSIS.md.
 */

/* ---------------------------------------------------------------------------
 * Transport operation codes (bits 7..5 of the first SPI byte)
 * ------------------------------------------------------------------------- */
#define RFID_CMD_READ_REG 0x40u  /* 0b010: read one register */
#define RFID_CMD_BURST_READ 0x60u /* 0b011: burst-read consecutive registers */
#define RFID_CMD_EXECUTE 0x80u   /* 0b100: command / stream execute */
#define RFID_REG_ADDR_MASK 0x1Fu /* bits 4..0: register address */
#define RFID_COUNT_MASK 0x7Fu    /* receive-count byte: bit 7 is a status flag */

/* ---------------------------------------------------------------------------
 * Register addresses used by the reset/init sequence
 * ------------------------------------------------------------------------- */
#define RFID_REG_CONFIG 0x00u          /* primary configuration */
#define RFID_REG_STATUS 0x01u          /* status: 0x02 = ready */
#define RFID_REG_PROTOCOL 0x09u        /* protocol configuration */
#define RFID_REG_AUX_CONFIG 0x0Bu      /* auxiliary configuration */
#define RFID_REG_TX_CONFIG 0x0Du       /* transmitter configuration */
#define RFID_REG_RF_CONFIG 0x14u       /* RF/field configuration */
#define RFID_REG_IRQ_FLAGS 0x18u       /* pending IRQ flags (write-clear) */
#define RFID_REG_RESPONSE_COUNT 0x1Cu  /* received-byte count for next burst */
#define RFID_REG_RESPONSE_FIFO 0x1Fu   /* start of the response FIFO */
#define RFID_REG_COMMAND 0x91u         /* command-register select in streams */

/* Configuration values written by the reference init sequence. */
#define RFID_CONFIG_VALUE 0x31u         /* reg 0x00 value */
#define RFID_PROTOCOL_CONFIG_VALUE 0x31u /* reg 0x09 value */
#define RFID_AUX_CONFIG_VALUE 0x07u     /* reg 0x0B value */
#define RFID_RF_CONFIG_VALUE 0x03u      /* reg 0x14 value */
#define RFID_TX_ENABLE_MASK 0xDFu       /* reg 0x0D OR mask (bit 5 kept clear) */
#define RFID_STATUS_READY 0x02u         /* reg 0x01 readiness value */
#define RFID_REG_CLEAR_VALUE 0x00u      /* clear a write-clear register */

/* Stream execute sub-opcode: the first byte is 0x80 | 0x0F = 0x8F. */
#define RFID_EXECUTE_SUBOP 0x0Fu
#define RFID_CMD_EXECUTE_STREAM (RFID_CMD_EXECUTE | RFID_EXECUTE_SUBOP)

/* ---------------------------------------------------------------------------
 * ISO/IEC 15693 inventory flags (the 0x3D command parameter)
 *
 *   bit 6    : subcarrier select   (0 = single subcarrier)
 *   bit 5    : data rate           (1 = high data rate)
 *   bit 4    : inventory flag      (1 = inventory command)
 *   bits 3:2 : time-slot count     (11 = 16 slots)
 *   bit 1    : AFI presence        (0 = AFI field present)
 *   bit 0    : sub-command present (1 = a sub-command byte follows)
 * ------------------------------------------------------------------------- */
#define RFID_INVENTORY_FLAGS_SINGLE_SUBCARRIER (0u << 6)
#define RFID_INVENTORY_FLAGS_DUAL_SUBCARRIER (1u << 6)
#define RFID_INVENTORY_FLAGS_LOW_DATARATE (0u << 5)
#define RFID_INVENTORY_FLAGS_HIGH_DATARATE (1u << 5)
#define RFID_INVENTORY_FLAGS_INVENTORY_SET (1u << 4)
#define RFID_INVENTORY_FLAGS_SLOTS_1 (0u << 2)
#define RFID_INVENTORY_FLAGS_SLOTS_4 (1u << 2)
#define RFID_INVENTORY_FLAGS_SLOTS_8 (2u << 2)
#define RFID_INVENTORY_FLAGS_SLOTS_16 (3u << 2)
#define RFID_INVENTORY_FLAGS_NO_AFI (0u << 1)
#define RFID_INVENTORY_FLAGS_WITH_AFI (1u << 1)
#define RFID_INVENTORY_FLAGS_WITH_SUBCMD (1u << 0)

/* Default inventory flags used by the reference poll stream: 0x3D. */
#define RFID_INVENTORY_FLAGS_DEFAULT                                  \
    (RFID_INVENTORY_FLAGS_SINGLE_SUBCARRIER |                         \
     RFID_INVENTORY_FLAGS_HIGH_DATARATE |                             \
     RFID_INVENTORY_FLAGS_INVENTORY_SET |                             \
     RFID_INVENTORY_FLAGS_SLOTS_16 | RFID_INVENTORY_FLAGS_NO_AFI |    \
     RFID_INVENTORY_FLAGS_WITH_SUBCMD)

/* ---------------------------------------------------------------------------
 * ISO/IEC 15693 command bytes and inventory payload fields
 * ------------------------------------------------------------------------- */
#define RFID_CMD_WRITE_SINGLE_BLOCK 0xC0u
#define RFID_CMD_WRITE_MULTIPLE_BLOCKS 0xF0u
#define RFID_AFI_ALL 0x00u              /* AFI = every application family */
#define RFID_SUBCMD_INVENTORY 0x30u     /* inventory sub-command */
#define RFID_INVENTORY_MASK_LEN 0x06u   /* mask length in bits */
#define RFID_INVENTORY_MASK_BYTE0 0x01u /* mask value, first byte */
#define RFID_INVENTORY_MASK_BYTE1 0x00u /* mask value, second byte */

/* Block selectors carried by the read/write streams.  They are fixed
 * reference values, not a slot index (the UID selects the card). */
#define RFID_READ_BLOCK_SELECTOR_0 0x22u
#define RFID_READ_BLOCK_SELECTOR_1 0x23u
#define RFID_WRITE_BLOCK_START 0x62u
#define RFID_WRITE_BLOCK_COUNT 0x21u
#define RFID_READ_TWO_BLOCK_SELECTOR_0 0x00u
#define RFID_READ_TWO_BLOCK_SELECTOR_1 0x01u

#endif /* FI_RFID_CONSTANTS_H */
