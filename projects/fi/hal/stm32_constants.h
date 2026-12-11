#ifndef STM32_CONSTANTS_H
#define STM32_CONSTANTS_H

/*
 * Semantic names for the STM32F0 register-level constants used by the FI HAL.
 * These are architectural values from the STM32F0 reference manual; naming
 * them keeps the register programming readable without changing the emitted
 * code.
 */

/* Flash controller.  The unlock-key macros are deliberately not named
 * FLASH_KEY1/FLASH_KEY2: the STM32F0 CMSIS device header already uses those
 * names for the KEYR key-bit masks, so a same-named macro here would clash
 * when this header and stm32f0xx.h share a translation unit. */
#define FLASH_PAGE_SIZE 0x400u       /* 1 KiB user page on STM32F042 */
#define FLASH_UNLOCK_KEY1 0x45670123u /* FPEC unlock key 1 */
#define FLASH_UNLOCK_KEY2 0xCDEF89ABu /* FPEC unlock key 2 */

/* Factory device UID (96-bit unique ID) location in system memory. */
#define FLASH_DEVICE_UID_ADDR 0x1FFFF7ACu

/* Vector table used by the SRAM relocation trampoline. */
#define VECTOR_TABLE_SRC_ADDR 0x08004000u
#define VECTOR_COPY_SIZE_WORDS 0x30u /* 48 words = 192 bytes (48 vectors) */

/* Memory map. */
#define SRAM_BASE_ADDR 0x20000000u

/* bxCAN. */
#define CAN_STD_ID_MASK 0x7FFu /* 11-bit standard identifier */
#define CAN_TI0R_STID_POS 21u  /* STID field position in TIR/RIR */
#define CAN_DLC_MASK 0x0Fu     /* low nibble of RDTR */
#define CAN_MAILBOX_COUNT 3u   /* TX mailboxes 0..2 */

/* EXTI configuration register: four bits per line select. */
#define EXTI_CR_MASK 0x0Fu

#endif /* STM32_CONSTANTS_H */
