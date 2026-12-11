/*
 * PM board adapter: STM32F405RG reference layout, direct CMSIS/register
 * access.  No STM32Cube HAL driver sources are used.
 *
 * Clock tree: HSE 8 MHz / M=8 -> 1 MHz; N=336 -> 336 MHz VCO; P=2 -> 168 MHz
 * SYSCLK; Q=7 -> 48 MHz PLL48CK (RNG/USB clock); APB1 /4 = 42 MHz, APB2 /2 =
 * 84 MHz.  Flash latency 5 WS.  SysTick is the 1 ms time base.
 *
 * Persistent store: append-only record log inside the EasyFlash window that
 * starts at 0x08040000 (PM report 1.4/8.1).  STM32F405 sectors 5..11 are
 * 128 KiB, so the logical "two 16 KiB slots" used by EasyFlash map onto the
 * first two 16 KiB blocks of sector 6 (0x08040000..0x08047FFF); sector 6 is
 * the erase unit and never overlaps the application image, which ends at
 * 0x08040000.  A record is
 *     magic u32 | flags u8 | klen u8 | vlen u8 | 0xFF | key | value | crc16
 * where the CRC16 (seed 0xFFFF) covers everything before it.  Records are
 * 4-byte aligned; every append re-verifies CRC, so a torn write is simply
 * ignored and the previous record remains the latest valid value.  When the
 * 32 KiB log window has no erased run left, the sector is erased and the
 * live key set (max 16 keys, 128-byte values) is rewritten; a power loss
 * during that compaction falls back to the module defaults.
 */

#include "pm_board_stm32f4.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pm/pm_app.h"
#include "pm_proto.h"
#include "rm/crypto/crc.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"

#include "stm32f405xx.h"

/* ----------------------------------------------------------------------- */
/* Tunables / board constants                                              */
/* ----------------------------------------------------------------------- */

#define PM_BOARD_SYSCLK 168000000u
#define PM_BOARD_PCLK1 42000000u
#define PM_BOARD_PCLK2 84000000u

#define PM_UART_GUARD 1000000u
#define PM_CAN_TX_GUARD 500000u
#define PM_CAN_ABORT_GUARD 100000u

/* APB1 42 MHz, 1 Mbit/s: BRP=3, TS1=11, TS2=2, SJW=1 ->
 * (1+11+2)*3 = 42 time quanta, sample point 85.7%. */
#define PM_CAN_BTR_1M (2u | (10u << 16) | (1u << 20))

#define PM_CAN_EXT_ID 0x1FFu
#define PM_CAN_EXT_FRAGMENT 8u

#define PM_ENV_BASE 0x08040000u
#define PM_ENV_BLOCK_SIZE 0x4000u
#define PM_ENV_BLOCKS 2u
#define PM_ENV_SPAN (PM_ENV_BLOCK_SIZE * PM_ENV_BLOCKS)
#define PM_ENV_SECTOR 6u
#define PM_ENV_MAGIC 0x454E5631u /* "1VNE" in little-endian byte order */
#define PM_ENV_FLAG_TOMB 0x01u
#define PM_ENV_HEADER 8u
#define PM_ENV_KEY_MAX 32u
#define PM_ENV_VALUE_MAX 128u
#define PM_ENV_MAX_ENTRIES 16u
#define PM_ENV_REC_MAX (PM_ENV_HEADER + PM_ENV_KEY_MAX + PM_ENV_VALUE_MAX + 2u)

#define PM_FLASH_SR_ERR                                                   \
    (FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR |                 \
     FLASH_SR_PGPERR | FLASH_SR_PGSERR)

/* ----------------------------------------------------------------------- */
/* State                                                                   */
/* ----------------------------------------------------------------------- */

static volatile uint32_t g_now_ms;
static bool g_ready;
static pm_hal_t g_hal;
static pm_app_t *g_app;

static pm_adc_frame_cb_t g_adc_cb;
static void *g_adc_cb_user;
static uint16_t g_adc_dma[PM_ADC_CHANNELS];
static uint16_t g_adc_frame[PM_ADC_CHANNELS];
static volatile uint32_t g_adc_frames;
static bool g_adc_running;

static pm_proto_uplink_t g_uplink;

typedef struct pm_ring {
    volatile uint8_t *buf;
    uint32_t mask;
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t drops;
} pm_ring_t;

static uint8_t g_service_ring_buf[2048];
static uint8_t g_a5_ring_buf[256];
static uint8_t g_mc_ring_buf[256];
static pm_ring_t g_service_ring;
static pm_ring_t g_a5_ring;
static pm_ring_t g_mc_ring;

typedef struct pm_env_entry {
    bool used;
    uint8_t klen;
    uint8_t vlen;
    char key[PM_ENV_KEY_MAX];
    uint8_t value[PM_ENV_VALUE_MAX];
} pm_env_entry_t;

static pm_env_entry_t g_env[PM_ENV_MAX_ENTRIES];
static uint32_t g_env_write_off;
static bool g_env_loaded;

/* ----------------------------------------------------------------------- */
/* Small helpers                                                           */
/* ----------------------------------------------------------------------- */

static uint32_t rd_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void ring_init(pm_ring_t *r, volatile uint8_t *buf, uint32_t size)
{
    r->buf = buf;
    r->mask = size - 1u;
    r->head = 0u;
    r->tail = 0u;
    r->drops = 0u;
}

static void ring_push(pm_ring_t *r, uint8_t byte)
{
    uint32_t next = (r->head + 1u) & r->mask;

    if (next == r->tail) {
        r->drops++;
        return;
    }
    r->buf[r->head] = byte;
    __DMB();
    r->head = next;
}

static size_t ring_read(pm_ring_t *r, uint8_t *dst, size_t cap)
{
    size_t n = 0u;

    __DMB();
    while ((n < cap) && (r->tail != r->head)) {
        dst[n++] = r->buf[r->tail];
        r->tail = (r->tail + 1u) & r->mask;
    }
    return n;
}

static pm_ring_t *ring_for_port(uint8_t port)
{
    switch (port) {
    case PM_UART_SHELL:
        return &g_service_ring;
    case PM_UART_A5:
        return &g_a5_ring;
    case PM_UART_PROTOCOL:
        return &g_mc_ring;
    default:
        return NULL;
    }
}

/* ----------------------------------------------------------------------- */
/* Clock tree, SysTick                                                     */
/* ----------------------------------------------------------------------- */

static bool wait_set(volatile uint32_t *reg, uint32_t mask, uint32_t guard)
{
    while (((*reg) & mask) == 0u) {
        if (--guard == 0u) {
            return false;
        }
    }
    return true;
}

static bool board_clock_168m(void)
{
    uint32_t guard;
    uint32_t cfgr;

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_VOS;

    /* The bootloader may hand over with SYSCLK on the PLL.  Return to HSI
     * before touching PLLCFGR, then park the PLL off. */
    RCC->CR |= RCC_CR_HSION;
    if (!wait_set(&RCC->CR, RCC_CR_HSIRDY, 1000000u)) {
        SystemCoreClock = 16000000u;
        return false;
    }
    cfgr = RCC->CFGR;
    cfgr &= ~RCC_CFGR_SW;
    RCC->CFGR = cfgr;
    guard = 1000000u;
    while ((RCC->CFGR & RCC_CFGR_SWS) != 0u) {
        if (--guard == 0u) {
            SystemCoreClock = 16000000u;
            return false;
        }
    }
    RCC->CR &= ~RCC_CR_PLLON;
    guard = 1000000u;
    while (((RCC->CR & RCC_CR_PLLRDY) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        SystemCoreClock = 16000000u;
        return false;
    }

    /* HSE 8 MHz.  If the crystal never starts, stay on HSI and report the
     * board as not ready; the safe output levels remain programmed. */
    RCC->CR |= RCC_CR_HSEON;
    if (!wait_set(&RCC->CR, RCC_CR_HSERDY, 1000000u)) {
        SystemCoreClock = 16000000u;
        return false;
    }

    /* 5 wait states are required at 168 MHz / 3.3 V. */
    FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY_Msk) |
                 FLASH_ACR_LATENCY_5WS | FLASH_ACR_PRFTEN |
                 FLASH_ACR_ICEN | FLASH_ACR_DCEN;

    /* AHB /1, APB1 /4 (42 MHz), APB2 /2 (84 MHz). */
    cfgr = RCC->CFGR;
    cfgr &= ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2 | RCC_CFGR_SW);
    cfgr |= RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;
    RCC->CFGR = cfgr;

    /* HSE 8 MHz / 8 = 1 MHz; 1 MHz * 336 = 336 MHz VCO; /2 = 168 MHz;
     * /7 = 48 MHz PLL48CK. */
    RCC->PLLCFGR = (8u << RCC_PLLCFGR_PLLM_Pos) |
                   (336u << RCC_PLLCFGR_PLLN_Pos) |
                   (0u << RCC_PLLCFGR_PLLP_Pos) |
                   RCC_PLLCFGR_PLLSRC_HSE |
                   (7u << RCC_PLLCFGR_PLLQ_Pos);
    RCC->CR |= RCC_CR_PLLON;
    guard = 1000000u;
    if (!wait_set(&RCC->CR, RCC_CR_PLLRDY, guard)) {
        SystemCoreClock = 16000000u;
        return false;
    }

    cfgr = RCC->CFGR;
    cfgr &= ~RCC_CFGR_SW;
    cfgr |= RCC_CFGR_SW_PLL;
    RCC->CFGR = cfgr;
    guard = 1000000u;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {
        if (--guard == 0u) {
            SystemCoreClock = 16000000u;
            return false;
        }
    }
    SystemCoreClock = PM_BOARD_SYSCLK;
    return true;
}

static void board_systick(void)
{
    SysTick->LOAD = (SystemCoreClock / 1000u) - 1u;
    SysTick->VAL = 0u;
    NVIC_SetPriority(SysTick_IRQn, 0u);
    /* Processor clock, tick interrupt, enable. */
    SysTick->CTRL = 0x7u;
}

void SysTick_Handler(void)
{
    ++g_now_ms;
}

/* ----------------------------------------------------------------------- */
/* GPIO / USART                                                            */
/* ----------------------------------------------------------------------- */

static GPIO_TypeDef *gpio_for_port(uint8_t port)
{
    switch (port) {
    case PM_GPIO_PORT_B:
        return GPIOB;
    case PM_GPIO_PORT_C:
        return GPIOC;
    case PM_GPIO_PORT_D:
        return GPIOD;
    default:
        return NULL;
    }
}

static void gpio_config(GPIO_TypeDef *g, uint32_t pin, uint32_t mode,
                        uint32_t pupd, uint32_t speed)
{
    uint32_t shift = pin * 2u;

    g->MODER = (g->MODER & ~(3u << shift)) | (mode << shift);
    g->PUPDR = (g->PUPDR & ~(3u << shift)) | (pupd << shift);
    g->OSPEEDR = (g->OSPEEDR & ~(3u << shift)) | (speed << shift);
}

static void gpio_af(GPIO_TypeDef *g, uint32_t pin, uint32_t af)
{
    uint32_t idx = pin >> 3u;
    uint32_t shift = (pin & 7u) * 4u;

    g->AFR[idx] = (g->AFR[idx] & ~(0xFu << shift)) | (af << shift);
}

/* Program the safe output levels before any clock/PLL wait so a bootloader
 * handing over with a live pin cannot keep an output high during HSE
 * startup or a clock-init failure. */
static void board_safe_outputs_early(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIODEN;
    (void)RCC->AHB1ENR;
    GPIOB->BSRR = (1u << 10) | (1u << 16) | (1u << 17) | (1u << 18);
    GPIOD->BSRR = (1u << 11) | (1u << 12);
    gpio_config(GPIOB, PM_GPIO_PIN_B0, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B1, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B2, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B10, 1u, 0u, 2u);
    gpio_config(GPIOD, PM_GPIO_PIN_D11, 1u, 0u, 2u);
    gpio_config(GPIOD, PM_GPIO_PIN_D12, 1u, 0u, 2u);
}

static void board_gpio(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN |
                    RCC_AHB1ENR_GPIOCEN | RCC_AHB1ENR_GPIODEN;
    (void)RCC->AHB1ENR;

    /* Safe state before the pins become outputs: PB0/1/2 low, PB10 high,
     * PD11/PD12 high. */
    GPIOB->BSRR = (1u << 10) | (1u << 16) | (1u << 17) | (1u << 18);
    GPIOD->BSRR = (1u << 11) | (1u << 12);

    /* PB0/1/2 power outputs, PB10 auxiliary output. */
    gpio_config(GPIOB, PM_GPIO_PIN_B0, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B1, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B2, 1u, 0u, 2u);
    gpio_config(GPIOB, PM_GPIO_PIN_B10, 1u, 0u, 2u);
    /* PD11/PD12 calibration control outputs, driven high. */
    gpio_config(GPIOD, PM_GPIO_PIN_D11, 1u, 0u, 2u);
    gpio_config(GPIOD, PM_GPIO_PIN_D12, 1u, 0u, 2u);

    /* Short-circuit inputs PB12/13/14: reference uses pull-ups and the
     * falling-edge detector (EXTI FTSR), not rising edge. */
    gpio_config(GPIOB, 12u, 0u, 1u, 0u);
    gpio_config(GPIOB, 13u, 0u, 1u, 0u);
    gpio_config(GPIOB, 14u, 0u, 1u, 0u);

    /* ADC pins PA0..PA4, PA7, PC0, PC2, PC3 in analog mode. */
    gpio_config(GPIOA, 0u, 3u, 0u, 0u);
    gpio_config(GPIOA, 1u, 3u, 0u, 0u);
    gpio_config(GPIOA, 2u, 3u, 0u, 0u);
    gpio_config(GPIOA, 3u, 3u, 0u, 0u);
    gpio_config(GPIOA, 4u, 3u, 0u, 0u);
    gpio_config(GPIOA, 7u, 3u, 0u, 0u);
    gpio_config(GPIOC, 0u, 3u, 0u, 0u);
    gpio_config(GPIOC, 2u, 3u, 0u, 0u);
    gpio_config(GPIOC, 3u, 3u, 0u, 0u);

    /* USART1 PA9 (TX) / PA10 (RX), AF7. */
    gpio_config(GPIOA, 9u, 2u, 0u, 3u);
    gpio_config(GPIOA, 10u, 2u, 1u, 0u);
    gpio_af(GPIOA, 9u, 7u);
    gpio_af(GPIOA, 10u, 7u);

    /* USART6 PC6 (TX) / PC7 (RX), AF8. */
    gpio_config(GPIOC, 6u, 2u, 0u, 3u);
    gpio_config(GPIOC, 7u, 2u, 1u, 0u);
    gpio_af(GPIOC, 6u, 8u);
    gpio_af(GPIOC, 7u, 8u);

    /* UART5 PC12 (TX) / PD2 (RX), AF8. */
    gpio_config(GPIOC, 12u, 2u, 0u, 3u);
    gpio_config(GPIOD, 2u, 2u, 1u, 0u);
    gpio_af(GPIOC, 12u, 8u);
    gpio_af(GPIOD, 2u, 8u);

    /* CAN1 PA11 (RX) / PA12 (TX), AF9. */
    gpio_config(GPIOA, 11u, 2u, 0u, 3u);
    gpio_config(GPIOA, 12u, 2u, 0u, 3u);
    gpio_af(GPIOA, 11u, 9u);
    gpio_af(GPIOA, 12u, 9u);

    /* CAN2 PB5 (RX) / PB6 (TX), AF9. */
    gpio_config(GPIOB, 5u, 2u, 0u, 3u);
    gpio_config(GPIOB, 6u, 2u, 0u, 3u);
    gpio_af(GPIOB, 5u, 9u);
    gpio_af(GPIOB, 6u, 9u);
}

static uint32_t uart_brr(uint32_t pclk, uint32_t baud)
{
    /* BRR is the 12.4 fixed-point divider PCLK / baud. */
    return (pclk + (baud / 2u)) / baud;
}

static void uart_init(USART_TypeDef *u, uint32_t brr, IRQn_Type irq)
{
    u->CR1 = 0u;
    u->CR2 = 0u;
    u->CR3 = 0u;
    u->BRR = brr;
    /* 8N1, RX interrupt, transmitter and receiver enabled. */
    u->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    NVIC_SetPriority(irq, 3u);
    NVIC_EnableIRQ(irq);
}

static void board_uarts(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN | RCC_APB2ENR_USART6EN;
    RCC->APB1ENR |= RCC_APB1ENR_UART5EN;
    (void)RCC->APB2ENR;
    (void)RCC->APB1ENR;

    ring_init(&g_service_ring, g_service_ring_buf, sizeof(g_service_ring_buf));
    ring_init(&g_a5_ring, g_a5_ring_buf, sizeof(g_a5_ring_buf));
    ring_init(&g_mc_ring, g_mc_ring_buf, sizeof(g_mc_ring_buf));

    uart_init(USART1, uart_brr(PM_BOARD_PCLK2, 921600u), USART1_IRQn);
    uart_init(USART6, uart_brr(PM_BOARD_PCLK2, 115200u), USART6_IRQn);
    uart_init(UART5, uart_brr(PM_BOARD_PCLK1, 2000000u), UART5_IRQn);
}

static void uart_rx_isr(USART_TypeDef *u, pm_ring_t *ring)
{
    uint32_t sr = u->SR;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE |
               USART_SR_NE | USART_SR_PE)) != 0u) {
        uint8_t byte = (uint8_t)u->DR; /* SR then DR clears the flags */

        if ((sr & USART_SR_RXNE) != 0u) {
            ring_push(ring, byte);
        }
    }
}

void USART1_IRQHandler(void)
{
    uart_rx_isr(USART1, &g_service_ring);
}

void USART6_IRQHandler(void)
{
    uart_rx_isr(USART6, &g_a5_ring);
}

void UART5_IRQHandler(void)
{
    uart_rx_isr(UART5, &g_mc_ring);
}

static rm_err_t usart_send(USART_TypeDef *u, const uint8_t *data, size_t len)
{
    size_t i;

    if ((data == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < len; ++i) {
        uint32_t guard = PM_UART_GUARD;

        while ((u->SR & USART_SR_TXE) == 0u) {
            if (--guard == 0u) {
                return RM_ERR_TIMEOUT;
            }
        }
        u->DR = data[i];
    }
    /* Wait for the last byte to leave the shift register so a following
     * state change cannot truncate it. */
    {
        uint32_t guard = PM_UART_GUARD;

        while ((u->SR & USART_SR_TC) == 0u) {
            if (--guard == 0u) {
                return RM_ERR_TIMEOUT;
            }
        }
    }
    return RM_OK;
}

/* ----------------------------------------------------------------------- */
/* EXTI short-circuit inputs                                               */
/* ----------------------------------------------------------------------- */

static void exti_clear_mask(uint16_t mask)
{
    EXTI->PR = mask;       /* write 1 clears the pending bit */
    EXTI->IMR &= ~(uint32_t)mask;
}

static void board_exti(void)
{
    uint32_t bits = (1u << 12) | (1u << 13) | (1u << 14);

    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    (void)RCC->APB2ENR;
    /* Lines 12..14 select port B (EXTICR value 1). */
    SYSCFG->EXTICR[3] = (SYSCFG->EXTICR[3] & ~0x0FFFu) | 0x0111u;
    EXTI->PR = bits;
    EXTI->RTSR &= ~bits;
    EXTI->FTSR |= bits; /* reference fault polarity: falling edge */
    EXTI->IMR |= bits;
    NVIC_SetPriority(EXTI15_10_IRQn, 2u);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void EXTI15_10_IRQHandler(void)
{
    uint32_t pending = EXTI->PR;

    if ((pending & PM_EXTI_SHOOTER) != 0u) {
        if (g_app != NULL) {
            (void)pm_app_handle_short(g_app, PM_EXTI_SHOOTER);
        }
        exti_clear_mask(PM_EXTI_SHOOTER);
    }
    if ((pending & PM_EXTI_GIMBAL) != 0u) {
        if (g_app != NULL) {
            (void)pm_app_handle_short(g_app, PM_EXTI_GIMBAL);
        }
        exti_clear_mask(PM_EXTI_GIMBAL);
    }
    if ((pending & PM_EXTI_CHASSIS) != 0u) {
        if (g_app != NULL) {
            (void)pm_app_handle_short(g_app, PM_EXTI_CHASSIS);
        }
        exti_clear_mask(PM_EXTI_CHASSIS);
    }
}

/* ----------------------------------------------------------------------- */
/* CAN1 / CAN2                                                             */
/* ----------------------------------------------------------------------- */

static bool can_enter_init(CAN_TypeDef *can)
{
    uint32_t guard = 1000000u;

    /* bxCAN leaves reset in Sleep mode; clear SLEEP and wait for SLAK
     * before requesting initialization. */
    can->MCR &= ~CAN_MCR_SLEEP;
    while (((can->MSR & CAN_MSR_SLAK) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    guard = 1000000u;
    can->MCR |= CAN_MCR_INRQ;
    while ((can->MSR & CAN_MSR_INAK) == 0u) {
        if (--guard == 0u) {
            return false;
        }
    }
    return true;
}

static bool can_leave_init(CAN_TypeDef *can)
{
    uint32_t guard = 1000000u;

    can->MCR &= ~CAN_MCR_INRQ;
    while ((can->MSR & CAN_MSR_INAK) != 0u) {
        if (--guard == 0u) {
            return false;
        }
    }
    return true;
}

static void can_filter_bank(uint32_t bank, bool enable)
{
    uint32_t bit = 1u << bank;

    if (enable) {
        CAN1->FA1R |= bit;
    } else {
        CAN1->FA1R &= ~bit;
    }
}

static bool board_can(void)
{
    bool ok = true;

    RCC->APB1ENR |= RCC_APB1ENR_CAN1EN | RCC_APB1ENR_CAN2EN;
    (void)RCC->APB1ENR;

    ok = can_enter_init(CAN1) && ok;
    ok = can_enter_init(CAN2) && ok;

    CAN1->BTR = PM_CAN_BTR_1M;
    CAN2->BTR = PM_CAN_BTR_1M;
    CAN1->MCR |= CAN_MCR_ABOM;
    CAN2->MCR |= CAN_MCR_ABOM;

    /* Accept every frame into FIFO0 on both controllers.  CAN1 uses bank 0;
     * CAN2 uses bank 14 (CAN2SB = 14). */
    CAN1->FMR |= CAN_FMR_FINIT;
    CAN1->FMR = (CAN1->FMR & ~CAN_FMR_CAN2SB) |
                (14u << CAN_FMR_CAN2SB_Pos);
    can_filter_bank(0u, false);
    can_filter_bank(14u, false);
    CAN1->FM1R &= ~((1u << 0) | (1u << 14));  /* mask mode */
    CAN1->FS1R |= (1u << 0) | (1u << 14);     /* 32-bit */
    CAN1->FFA1R &= ~((1u << 0) | (1u << 14)); /* FIFO0 */
    CAN1->sFilterRegister[0].FR1 = 0u;
    CAN1->sFilterRegister[0].FR2 = 0u;
    CAN1->sFilterRegister[14].FR1 = 0u;
    CAN1->sFilterRegister[14].FR2 = 0u;
    can_filter_bank(0u, true);
    can_filter_bank(14u, true);
    CAN1->FMR &= ~CAN_FMR_FINIT;

    ok = can_leave_init(CAN1) && ok;
    ok = can_leave_init(CAN2) && ok;
    return ok;
}

static rm_err_t can_tx(CAN_TypeDef *can, uint32_t id, const uint8_t *data,
                       uint8_t len)
{
    uint32_t mailbox;
    uint32_t tdlr;
    uint32_t tdhr;

    if ((id > 0x7FFu) || (len > 8u) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    for (mailbox = 0u; mailbox < 3u; ++mailbox) {
        if ((can->sTxMailBox[mailbox].TIR & CAN_TI0R_TXRQ) == 0u) {
            break;
        }
    }
    if (mailbox == 3u) {
        return RM_ERR_BUSY;
    }
    /* Drop any completion flag left over from an earlier abort so the wait
     * below cannot mistake it for this request's completion. */
    can->TSR = CAN_TSR_RQCP0 << (8u * mailbox);

    tdlr = (uint32_t)((len > 0u) ? data[0] : 0u) |
           ((uint32_t)((len > 1u) ? data[1] : 0u) << 8) |
           ((uint32_t)((len > 2u) ? data[2] : 0u) << 16) |
           ((uint32_t)((len > 3u) ? data[3] : 0u) << 24);
    tdhr = (uint32_t)((len > 4u) ? data[4] : 0u) |
           ((uint32_t)((len > 5u) ? data[5] : 0u) << 8) |
           ((uint32_t)((len > 6u) ? data[6] : 0u) << 16) |
           ((uint32_t)((len > 7u) ? data[7] : 0u) << 24);

    can->sTxMailBox[mailbox].TIR = (id << 21);
    can->sTxMailBox[mailbox].TDTR = len;
    can->sTxMailBox[mailbox].TDLR = tdlr;
    can->sTxMailBox[mailbox].TDHR = tdhr;
    can->sTxMailBox[mailbox].TIR |= CAN_TI0R_TXRQ;

    {
        uint32_t shift = 8u * mailbox;
        uint32_t rqcp = CAN_TSR_RQCP0 << shift;
        uint32_t txok = CAN_TSR_TXOK0 << shift;
        uint32_t terr = CAN_TSR_TERR0 << shift;
        uint32_t abrq = CAN_TSR_ABRQ0 << shift;
        uint32_t guard = PM_CAN_TX_GUARD;

        while ((can->TSR & rqcp) == 0u) {
            if (--guard == 0u) {
                /* Abort a request that did not complete in time so a later
                 * retry cannot duplicate a frame that is still pending. */
                can->TSR = abrq;
                guard = PM_CAN_ABORT_GUARD;
                while (((can->TSR & abrq) != 0u) && (--guard != 0u)) {
                }
                /* The request may have completed just as the abort was
                 * issued; report that as success instead of a false
                 * timeout. */
                if (((can->TSR & txok) != 0u) && ((can->TSR & terr) == 0u)) {
                    can->TSR = rqcp;
                    return RM_OK;
                }
                can->TSR = rqcp;
                return RM_ERR_TIMEOUT;
            }
        }
        if (((can->TSR & txok) == 0u) || ((can->TSR & terr) != 0u)) {
            can->TSR = rqcp;
            return RM_ERR_IO;
        }
        can->TSR = rqcp;
    }
    return RM_OK;
}

static void can_drain_rx(CAN_TypeDef *can, uint8_t bus)
{
    while ((can->RF0R & CAN_RF0R_FMP0) != 0u) {
        uint32_t rir = can->sFIFOMailBox[0].RIR;
        uint32_t rdtr = can->sFIFOMailBox[0].RDTR;
        uint32_t rdlr = can->sFIFOMailBox[0].RDLR;
        uint32_t rdhr = can->sFIFOMailBox[0].RDHR;
        uint32_t id;
        uint8_t len;
        uint8_t data[8];
        bool extended = (rir & CAN_RI0R_IDE) != 0u;

        if (extended) {
            id = (rir >> 3) & 0x1FFFFFFFu;
        } else {
            id = (rir >> CAN_RI0R_STID_Pos) & 0x7FFu;
        }
        len = (uint8_t)(rdtr & CAN_RDT0R_DLC);
        if (len > 8u) {
            len = 8u;
        }
        data[0] = (uint8_t)rdlr;
        data[1] = (uint8_t)(rdlr >> 8);
        data[2] = (uint8_t)(rdlr >> 16);
        data[3] = (uint8_t)(rdlr >> 24);
        data[4] = (uint8_t)rdhr;
        data[5] = (uint8_t)(rdhr >> 8);
        data[6] = (uint8_t)(rdhr >> 16);
        data[7] = (uint8_t)(rdhr >> 24);
        can->RF0R = CAN_RF0R_RFOM0;
        if (g_app != NULL) {
            (void)pm_can_motor_rx(&g_app->can, bus, id, extended, data, len);
        }
    }
}

/* These handlers are provided as strong symbols; the board polls the FIFOs
 * from the main loop, so the RX interrupts are left disabled in NVIC. */
void CAN1_RX0_IRQHandler(void)
{
    can_drain_rx(CAN1, PM_CAN_BUS_1);
}

void CAN2_RX0_IRQHandler(void)
{
    can_drain_rx(CAN2, PM_CAN_BUS_2);
}

/* ----------------------------------------------------------------------- */
/* ADC1 + DMA2 Stream0                                                     */
/* ----------------------------------------------------------------------- */

static void board_adc_config(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
    (void)RCC->APB2ENR;
    (void)RCC->AHB1ENR;

    /* PCLK2 / 4 = 21 MHz ADC clock. */
    ADC123_COMMON->CCR = (ADC123_COMMON->CCR & ~(3u << 16)) | (1u << 16);

    ADC1->CR1 = ADC_CR1_SCAN;
    ADC1->CR2 = 0u;
    /* 84-cycle sample time on all nine channels. */
    ADC1->SMPR1 = (4u << 0) | (4u << 6) | (4u << 9); /* ch10, ch12, ch13 */
    ADC1->SMPR2 = (4u << 0) | (4u << 3) | (4u << 6) | (4u << 9) |
                  (4u << 12) | (4u << 21);           /* ch0..4, ch7 */
    /* 9 conversions: 0,1,2,3,4,7,10,12,13. */
    ADC1->SQR1 = (8u << ADC_SQR1_L_Pos);
    ADC1->SQR2 = (10u << 0) | (12u << 5) | (13u << 10);
    ADC1->SQR3 = (0u << 0) | (1u << 5) | (2u << 10) | (3u << 15) |
                 (4u << 20) | (7u << 25);

    /* DMA2 Stream0, channel 0, circular 16-bit, 9 samples. */
    DMA2_Stream0->CR = 0u;
    while ((DMA2_Stream0->CR & DMA_SxCR_EN) != 0u) {
    }
    DMA2->LIFCR = DMA_LIFCR_CFEIF0 | DMA_LIFCR_CDMEIF0 |
                  DMA_LIFCR_CTEIF0 | DMA_LIFCR_CHTIF0 | DMA_LIFCR_CTCIF0;
    DMA2_Stream0->PAR = (uint32_t)(uintptr_t)&ADC1->DR;
    DMA2_Stream0->M0AR = (uint32_t)(uintptr_t)g_adc_dma;
    DMA2_Stream0->NDTR = PM_ADC_CHANNELS;
    DMA2_Stream0->FCR = 0u; /* direct mode */
    DMA2_Stream0->CR = (0u << DMA_SxCR_CHSEL_Pos) |
                       DMA_SxCR_MSIZE_0 | DMA_SxCR_PSIZE_0 |
                       DMA_SxCR_MINC | DMA_SxCR_CIRC | DMA_SxCR_TCIE |
                       (2u << DMA_SxCR_PL_Pos);
    NVIC_SetPriority(DMA2_Stream0_IRQn, 1u);
    NVIC_EnableIRQ(DMA2_Stream0_IRQn);

    /* TIM2 paces one 9-channel scan every 2 ms (84 MHz timer clock / 8400 =
     * 10 kHz; ARR 19 = 20 ticks).  The fast protection therefore sees the
     * same 2 ms frame interval the POWER task integrates. */
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    (void)RCC->APB1ENR;
    TIM2->PSC = 8399u;
    TIM2->ARR = 19u;
    TIM2->CR2 = (TIM2->CR2 & ~TIM_CR2_MMS_Msk) | TIM_CR2_MMS_1;
    TIM2->CNT = 0u;
    TIM2->EGR = TIM_EGR_UG;

    /* External trigger TIM2_TRGO (EXTSEL 0b0110), rising edge, one scan per
     * trigger; DMA requests follow each conversion. */
    ADC1->CR2 = ADC_CR2_DMA | ADC_CR2_DDS | ADC_CR2_EXTEN_0 |
                (6u << ADC_CR2_EXTSEL_Pos);
}

static rm_err_t board_adc_start(pm_adc_frame_cb_t cb, void *cb_user,
                                void *hal_user)
{
    uint32_t guard;

    (void)hal_user;
    if (cb == NULL) {
        return RM_ERR_PARAM;
    }
    if (g_adc_running) {
        TIM2->CR1 &= ~TIM_CR1_CEN;
        ADC1->CR2 &= ~(ADC_CR2_ADON | ADC_CR2_SWSTART);
        DMA2_Stream0->CR &= ~DMA_SxCR_EN;
        guard = 1000000u;
        while (((DMA2_Stream0->CR & DMA_SxCR_EN) != 0u) && (--guard != 0u)) {
        }
        g_adc_running = false;
    }
    g_adc_cb = cb;
    g_adc_cb_user = cb_user;

    DMA2->LIFCR = DMA_LIFCR_CFEIF0 | DMA_LIFCR_CDMEIF0 |
                  DMA_LIFCR_CTEIF0 | DMA_LIFCR_CHTIF0 | DMA_LIFCR_CTCIF0;
    DMA2_Stream0->PAR = (uint32_t)(uintptr_t)&ADC1->DR;
    DMA2_Stream0->M0AR = (uint32_t)(uintptr_t)g_adc_dma;
    DMA2_Stream0->NDTR = PM_ADC_CHANNELS;
    DMA2_Stream0->CR |= DMA_SxCR_EN;

    ADC1->CR2 |= ADC_CR2_ADON;
    /* tSTAB is at most 10 us; this is a deliberately generous settle loop. */
    for (volatile uint32_t i = 0u; i < 2000u; ++i) {
    }
    TIM2->CNT = 0u;
    TIM2->CR1 |= TIM_CR1_CEN;
    g_adc_running = true;
    return RM_OK;
}

static void board_adc_stop(void *hal_user)
{
    (void)hal_user;
    TIM2->CR1 &= ~TIM_CR1_CEN;
    ADC1->CR2 &= ~(ADC_CR2_ADON | ADC_CR2_SWSTART);
    DMA2_Stream0->CR &= ~DMA_SxCR_EN;
    g_adc_cb = NULL;
    g_adc_cb_user = NULL;
    g_adc_running = false;
}

void DMA2_Stream0_IRQHandler(void)
{
    uint32_t flags = DMA2->LISR;

    if ((flags & DMA_LISR_TCIF0) != 0u) {
        DMA2->LIFCR = DMA_LIFCR_CTCIF0;
        for (uint32_t i = 0u; i < PM_ADC_CHANNELS; ++i) {
            g_adc_frame[i] = g_adc_dma[i];
        }
        __DMB();
        ++g_adc_frames;
        if (g_adc_cb != NULL) {
            g_adc_cb(g_adc_cb_user, g_adc_frame, PM_ADC_CHANNELS);
        }
    }
    if ((flags & (DMA_LISR_TEIF0 | DMA_LISR_DMEIF0 | DMA_LISR_FEIF0)) != 0u) {
        DMA2->LIFCR = (DMA_LIFCR_CTEIF0 | DMA_LIFCR_CDMEIF0 |
                       DMA_LIFCR_CFEIF0) & flags;
    }
}

/* ----------------------------------------------------------------------- */
/* Persistent key/value store (EasyFlash-compatible semantics)             */
/* ----------------------------------------------------------------------- */

static const uint8_t *env_flash_ptr(uint32_t off)
{
    return (const uint8_t *)(uintptr_t)(PM_ENV_BASE + off);
}

static pm_env_entry_t *env_cache_find(const char *key, size_t klen)
{
    size_t i;

    for (i = 0u; i < PM_ENV_MAX_ENTRIES; ++i) {
        if (g_env[i].used && (g_env[i].klen == klen) &&
            (memcmp(g_env[i].key, key, klen) == 0)) {
            return &g_env[i];
        }
    }
    return NULL;
}

static pm_env_entry_t *env_cache_alloc(void)
{
    size_t i;

    for (i = 0u; i < PM_ENV_MAX_ENTRIES; ++i) {
        if (!g_env[i].used) {
            return &g_env[i];
        }
    }
    return NULL;
}

static void env_cache_remove(const char *key, size_t klen)
{
    pm_env_entry_t *entry = env_cache_find(key, klen);

    if (entry != NULL) {
        (void)memset(entry, 0, sizeof(*entry));
    }
}

static bool env_record_parse(uint32_t off, uint8_t *flags, uint8_t *klen,
                             uint8_t *vlen, uint32_t *total)
{
    const uint8_t *p;
    uint32_t raw;
    uint16_t crc;

    if ((off + PM_ENV_HEADER) > PM_ENV_SPAN) {
        return false;
    }
    p = env_flash_ptr(off);
    if (rd_le32(p) != PM_ENV_MAGIC) {
        return false;
    }
    *flags = p[4];
    *klen = p[5];
    *vlen = p[6];
    if ((*klen == 0u) || (*klen >= PM_ENV_KEY_MAX) ||
        (*vlen > PM_ENV_VALUE_MAX)) {
        return false;
    }
    raw = PM_ENV_HEADER + (uint32_t)*klen + (uint32_t)*vlen + 2u;
    if ((off + raw) > PM_ENV_SPAN) {
        return false;
    }
    crc = (uint16_t)rd_le16(p + raw - 2u);
    if (rm_crc16_calc(p, raw - 2u, 0xFFFFu) != crc) {
        return false;
    }
    *total = (raw + 3u) & ~3u;
    return true;
}

static void env_cache_load(void)
{
    uint32_t off = 0u;
    uint32_t write_off = 0u;

    (void)memset(g_env, 0, sizeof(g_env));
    while ((off + PM_ENV_HEADER) <= PM_ENV_SPAN) {
        uint8_t flags = 0u;
        uint8_t klen = 0u;
        uint8_t vlen = 0u;
        uint32_t total = 0u;

        if (env_record_parse(off, &flags, &klen, &vlen, &total)) {
            const uint8_t *p = env_flash_ptr(off);
            const char *key = (const char *)(p + PM_ENV_HEADER);

            if ((flags & PM_ENV_FLAG_TOMB) != 0u) {
                env_cache_remove(key, klen);
            } else {
                pm_env_entry_t *entry = env_cache_find(key, klen);

                if (entry == NULL) {
                    entry = env_cache_alloc();
                }
                if (entry != NULL) {
                    entry->used = true;
                    entry->klen = klen;
                    entry->vlen = vlen;
                    (void)memcpy(entry->key, key, klen);
                    entry->key[klen] = '\0';
                    if (vlen != 0u) {
                        (void)memcpy(entry->value, p + PM_ENV_HEADER + klen,
                                     vlen);
                    }
                }
            }
            off += total;
            if (off > write_off) {
                write_off = off;
            }
        } else {
            /* Torn or foreign record: rescan on the next 4-byte boundary.
             * A partially written header may consume more than four bytes,
             * but the first erased run is found by the append scan. */
            off += 4u;
        }
    }
    g_env_write_off = write_off;
}

static uint32_t env_build_record(const char *key, uint8_t klen,
                                 const uint8_t *value, uint8_t vlen,
                                 uint8_t flags, uint8_t *rec)
{
    uint32_t raw = PM_ENV_HEADER + (uint32_t)klen + (uint32_t)vlen + 2u;
    uint16_t crc;

    wr_le32(rec, PM_ENV_MAGIC);
    rec[4] = flags;
    rec[5] = klen;
    rec[6] = vlen;
    rec[7] = 0xFFu;
    (void)memcpy(&rec[PM_ENV_HEADER], key, klen);
    if (vlen != 0u) {
        (void)memcpy(&rec[PM_ENV_HEADER + klen], value, vlen);
    }
    crc = rm_crc16_calc(rec, raw - 2u, 0xFFFFu);
    wr_le16(&rec[raw - 2u], crc);
    return raw;
}

static void env_flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = 0x45670123u;
        FLASH->KEYR = 0xCDEF89ABu;
    }
}

static void env_flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

static void env_flash_clear_errors(void)
{
    FLASH->SR = PM_FLASH_SR_ERR | FLASH_SR_EOP;
}

static bool env_flash_program(uint32_t off, const uint8_t *buf, uint32_t len)
{
    bool ok = true;
    uint32_t i;

    env_flash_unlock();
    env_flash_clear_errors();
    FLASH->CR &= ~FLASH_CR_PSIZE_Msk; /* byte programming */
    FLASH->CR |= FLASH_CR_PG;
    for (i = 0u; i < len; ++i) {
        uint32_t guard = 1000000u;

        *(volatile uint8_t *)(uintptr_t)(PM_ENV_BASE + off + i) = buf[i];
        while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
            if (--guard == 0u) {
                ok = false;
                break;
            }
        }
        if (!ok || ((FLASH->SR & PM_FLASH_SR_ERR) != 0u)) {
            ok = false;
            break;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;
    env_flash_clear_errors();
    env_flash_lock();
    return ok;
}

static bool env_flash_erase_sector(void)
{
    bool ok;
    /* A 128 KiB F405 sector erase can take seconds; the guard must outlast
     * the worst-case BSY time, otherwise the caller would resume while the
     * sector is still being erased and lose the log. */
    uint32_t guard = 0xFFFFFFFFu;
    uint32_t cr;

    env_flash_unlock();
    env_flash_clear_errors();
    /* Select the sector first, then start the erase in a separate write. */
    cr = FLASH->CR & ~(FLASH_CR_SNB_Msk | FLASH_CR_MER);
    cr |= FLASH_CR_SER |
          ((PM_ENV_SECTOR << FLASH_CR_SNB_Pos) & FLASH_CR_SNB_Msk);
    FLASH->CR = cr;
    FLASH->CR |= FLASH_CR_STRT;
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
        if (--guard == 0u) {
            break;
        }
    }
    ok = (guard != 0u) && ((FLASH->SR & PM_FLASH_SR_ERR) == 0u);
    FLASH->CR &= ~FLASH_CR_SER;
    env_flash_clear_errors();
    env_flash_lock();
    return ok;
}

static bool env_slot_blank(uint32_t off, uint32_t len)
{
    const uint8_t *p = env_flash_ptr(off);
    uint32_t i;

    for (i = 0u; i < len; ++i) {
        if (p[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

static uint32_t env_find_slot(uint32_t need)
{
    uint32_t off = (g_env_write_off + 3u) & ~3u;

    while ((off + need) <= PM_ENV_SPAN) {
        if (env_slot_blank(off, need)) {
            return off;
        }
        off += 4u;
    }
    return PM_ENV_SPAN;
}

static bool env_compact(void)
{
    uint8_t rec[PM_ENV_REC_MAX];
    uint32_t cursor = 0u;
    uint32_t irq = __get_PRIMASK();
    bool ok;
    size_t i;

    __disable_irq();
    ok = env_flash_erase_sector();
    if (ok) {
        for (i = 0u; i < PM_ENV_MAX_ENTRIES; ++i) {
            uint32_t raw;

            if (!g_env[i].used) {
                continue;
            }
            raw = env_build_record(g_env[i].key, g_env[i].klen,
                                   g_env[i].value, g_env[i].vlen, 0u, rec);
            if (!env_flash_program(cursor, rec, raw)) {
                ok = false;
                break;
            }
            cursor += (raw + 3u) & ~3u;
        }
    }
    g_env_write_off = cursor;
    __set_PRIMASK(irq);
    return ok;
}

static rm_err_t env_append(const char *key, uint8_t klen,
                           const uint8_t *value, uint8_t vlen, uint8_t flags)
{
    uint8_t rec[PM_ENV_REC_MAX];
    uint32_t raw = env_build_record(key, klen, value, vlen, flags, rec);
    uint32_t total = (raw + 3u) & ~3u;
    uint32_t off = env_find_slot(total);
    uint32_t irq;
    bool ok;

    if (off == PM_ENV_SPAN) {
        /* Compaction erases a 128 KiB sector with interrupts masked.  Never
         * do that while a power output is on: fail the save (the command
         * layer rolls back) instead of opening a multi-second protection
         * blackout on a live channel. */
        if ((g_app != NULL) &&
            (pm_output_status_mask(&g_app->output) != 0u)) {
            return RM_ERR_BUSY;
        }
        if (!env_compact()) {
            return RM_ERR_IO;
        }
        off = env_find_slot(total);
        if (off == PM_ENV_SPAN) {
            return RM_ERR_NOMEM;
        }
    }
    irq = __get_PRIMASK();
    __disable_irq();
    ok = env_flash_program(off, rec, raw);
    if (ok) {
        g_env_write_off = off + total;
    }
    __set_PRIMASK(irq);
    return ok ? RM_OK : RM_ERR_IO;
}

static void env_store_init(void)
{
    env_cache_load();
    g_env_loaded = true;
}

static rm_err_t board_env_get(const char *key, void *buf, size_t cap,
                              size_t *out_len, void *hal_user)
{
    size_t klen;
    pm_env_entry_t *entry;

    (void)hal_user;
    if ((key == NULL) || (buf == NULL) || (out_len == NULL)) {
        return RM_ERR_PARAM;
    }
    if (!g_env_loaded) {
        return RM_ERR_STATE;
    }
    klen = strlen(key);
    entry = env_cache_find(key, klen);
    if (entry == NULL) {
        return RM_ERR_NOT_FOUND;
    }
    if (cap < entry->vlen) {
        return RM_ERR_LEN;
    }
    if (entry->vlen != 0u) {
        (void)memcpy(buf, entry->value, entry->vlen);
    }
    *out_len = entry->vlen;
    return RM_OK;
}

static rm_err_t board_env_set(const char *key, const void *buf, size_t len,
                              void *hal_user)
{
    size_t klen;
    pm_env_entry_t *entry;
    rm_err_t rc;

    (void)hal_user;
    if ((key == NULL) || (buf == NULL)) {
        return RM_ERR_PARAM;
    }
    klen = strlen(key);
    if ((klen == 0u) || (klen >= PM_ENV_KEY_MAX) ||
        (len > PM_ENV_VALUE_MAX)) {
        return RM_ERR_PARAM;
    }
    if (!g_env_loaded) {
        return RM_ERR_STATE;
    }
    entry = env_cache_find(key, klen);
    if ((entry == NULL) && (env_cache_alloc() == NULL)) {
        return RM_ERR_NOMEM;
    }
    rc = env_append(key, (uint8_t)klen, (const uint8_t *)buf, (uint8_t)len,
                    0u);
    if (rc != RM_OK) {
        return rc;
    }
    if (entry == NULL) {
        entry = env_cache_find(key, klen);
    }
    if (entry == NULL) {
        entry = env_cache_alloc();
    }
    if (entry != NULL) {
        entry->used = true;
        entry->klen = (uint8_t)klen;
        entry->vlen = (uint8_t)len;
        (void)memcpy(entry->key, key, klen);
        entry->key[klen] = '\0';
        if (len != 0u) {
            (void)memcpy(entry->value, buf, len);
        }
    }
    return RM_OK;
}

static rm_err_t board_env_erase(const char *key, void *hal_user)
{
    size_t klen;
    pm_env_entry_t *entry;
    rm_err_t rc;

    (void)hal_user;
    if ((key == NULL) || !g_env_loaded) {
        return RM_ERR_PARAM;
    }
    klen = strlen(key);
    entry = env_cache_find(key, klen);
    if (entry == NULL) {
        return RM_ERR_NOT_FOUND;
    }
    rc = env_append(key, (uint8_t)klen, NULL, 0u, PM_ENV_FLAG_TOMB);
    if (rc != RM_OK) {
        return rc;
    }
    (void)memset(entry, 0, sizeof(*entry));
    return RM_OK;
}

/* ----------------------------------------------------------------------- */
/* HAL operations                                                          */
/* ----------------------------------------------------------------------- */

static rm_err_t board_gpio_write(uint8_t port, uint8_t pin, bool level,
                                 void *hal_user)
{
    GPIO_TypeDef *gpio = gpio_for_port(port);

    (void)hal_user;
    if ((gpio == NULL) || (pin > 15u)) {
        return RM_ERR_PARAM;
    }
    if (level) {
        gpio->BSRR = 1u << pin;
    } else {
        gpio->BSRR = 1u << (pin + 16u);
    }
    return RM_OK;
}

static rm_err_t board_gpio_read(uint8_t port, uint8_t pin, bool *level,
                                void *hal_user)
{
    GPIO_TypeDef *gpio = gpio_for_port(port);

    (void)hal_user;
    if ((gpio == NULL) || (pin > 15u) || (level == NULL)) {
        return RM_ERR_PARAM;
    }
    *level = ((gpio->IDR & (1u << pin)) != 0u);
    return RM_OK;
}

static rm_err_t board_gpio_toggle(uint8_t port, uint8_t pin, void *hal_user)
{
    GPIO_TypeDef *gpio = gpio_for_port(port);

    (void)hal_user;
    if ((gpio == NULL) || (pin > 15u)) {
        return RM_ERR_PARAM;
    }
    if ((gpio->ODR & (1u << pin)) != 0u) {
        gpio->BSRR = 1u << (pin + 16u);
    } else {
        gpio->BSRR = 1u << pin;
    }
    return RM_OK;
}

static bool board_exti_pending(uint16_t mask, void *hal_user)
{
    (void)hal_user;
    return (EXTI->PR & mask) != 0u;
}

static rm_err_t board_exti_clear(uint16_t mask, void *hal_user)
{
    (void)hal_user;
    exti_clear_mask(mask);
    return RM_OK;
}

static rm_err_t board_exti_enable(uint16_t mask, void *hal_user)
{
    (void)hal_user;
    /* Do not clear EXTI->PR here: an edge that arrived during the ON
     * transaction must remain pending and reach the ISR.  The command checks
     * pending/level before driving the pin and never consumes it. */
    EXTI->IMR |= (uint32_t)mask;
    return RM_OK;
}

static rm_err_t board_exti_trigger(uint16_t mask, void *hal_user)
{
    (void)hal_user;
    /* A software trigger must still reach the ISR after a previous short
     * masked the line. */
    EXTI->IMR |= (uint32_t)mask;
    EXTI->SWIER = mask;
    return RM_OK;
}

static rm_err_t board_can_send(uint8_t bus, uint32_t id, const uint8_t *data,
                               uint8_t len, void *hal_user)
{
    (void)hal_user;
    if (bus == PM_CAN_BUS_1) {
        return can_tx(CAN1, id, data, len);
    }
    if (bus == PM_CAN_BUS_2) {
        return can_tx(CAN2, id, data, len);
    }
    return RM_ERR_PARAM;
}

/* The A5 extension stream shares USART6 with its diagnostic loopback. */
static rm_err_t board_can_ext_send(const uint8_t *data, size_t len,
                                   void *hal_user)
{
    (void)hal_user;
    if ((data == NULL) || (len > PM_A5_MAX_FRAME)) {
        return RM_ERR_PARAM;
    }
    return usart_send(USART6, data, len);
}

static rm_err_t board_frame_send(rm_addr_t receiver, uint16_t cmd,
                                 const uint8_t *payload, size_t len,
                                 void *hal_user)
{
    const pm_cmd_state_t *state = (g_app != NULL) ? &g_app->commands.state
                                                  : NULL;

    (void)hal_user;
    return pm_proto_send_uplink(&g_uplink, &g_hal, state, receiver, cmd,
                                 payload, len);
}

static rm_err_t board_uart_send(uint8_t port, const uint8_t *data, size_t len,
                                void *hal_user)
{
    (void)hal_user;
    switch (port) {
    case PM_UART_SHELL:
        return usart_send(USART1, data, len);
    case PM_UART_A5:
        return usart_send(USART6, data, len);
    case PM_UART_PROTOCOL:
        return usart_send(UART5, data, len);
    default:
        return RM_ERR_PARAM;
    }
}

static rm_err_t board_uid_read(uint8_t out[12], void *hal_user)
{
    (void)hal_user;
    if (out == NULL) {
        return RM_ERR_PARAM;
    }
    (void)memcpy(out, (const void *)(uintptr_t)0x1FFF7A10u, 12u);
    return RM_OK;
}

static rm_err_t board_rng(uint8_t *buf, size_t len, void *hal_user)
{
    size_t i = 0u;

    (void)hal_user;
    if ((buf == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    RCC->AHB2ENR |= RCC_AHB2ENR_RNGEN;
    (void)RCC->AHB2ENR;
    if ((RNG->CR & RNG_CR_RNGEN) == 0u) {
        RNG->CR = RNG_CR_RNGEN;
    }
    while (i < len) {
        uint32_t guard = 1000000u;
        uint32_t random;

        while ((RNG->SR & RNG_SR_DRDY) == 0u) {
            if ((RNG->SR & (RNG_SR_SEIS | RNG_SR_CEIS)) != 0u) {
                RNG->SR = 0u;
            }
            if (--guard == 0u) {
                return RM_ERR_TIMEOUT;
            }
        }
        random = RNG->DR;
        for (uint32_t k = 0u; (k < 4u) && (i < len); ++k) {
            buf[i++] = (uint8_t)(random >> (8u * k));
        }
    }
    return RM_OK;
}

static uint32_t board_now_ms(void *hal_user)
{
    (void)hal_user;
    return g_now_ms;
}

static void board_delay_ms(uint32_t ms, void *hal_user)
{
    uint32_t start = g_now_ms;
    uint32_t limit = (ms > 60000u) ? 60000u : ms;
    uint32_t spins = 0u;

    (void)hal_user;
    while ((uint32_t)(g_now_ms - start) < limit) {
        /* Bounded fallback for a caller that runs with interrupts masked and
         * therefore never sees SysTick advance. */
        if (++spins > 200000000u) {
            break;
        }
    }
}

#define PM_LOG_DEPTH 8u
#define PM_LOG_LEN 64u
static char g_log_q[PM_LOG_DEPTH][PM_LOG_LEN];
static uint8_t g_log_head;
static uint8_t g_log_count;
static uint32_t g_log_dropped;

/* Log from the protection ISRs must not block on the shell UART; enqueue and
 * let pm_board_stm32f4_poll() do the blocking send outside the ISR. */
static rm_err_t board_log(const char *msg, void *hal_user)
{
    uint32_t irq;
    char *slot;

    (void)hal_user;
    if (msg == NULL) {
        return RM_ERR_PARAM;
    }
    irq = __get_PRIMASK();
    __disable_irq();
    if (g_log_count >= PM_LOG_DEPTH) {
        ++g_log_dropped;
        __set_PRIMASK(irq);
        return RM_OK; /* never fail the protection path on a busy log */
    }
    slot = g_log_q[(g_log_head + g_log_count) % PM_LOG_DEPTH];
    (void)strncpy(slot, msg, PM_LOG_LEN - 1u);
    slot[PM_LOG_LEN - 1u] = '\0';
    ++g_log_count;
    __set_PRIMASK(irq);
    return RM_OK;
}

static void board_log_drain(void)
{
    while (g_log_count != 0u) {
        char msg[PM_LOG_LEN];
        uint32_t irq = __get_PRIMASK();

        __disable_irq();
        if (g_log_count == 0u) {
            __set_PRIMASK(irq);
            break;
        }
        (void)memcpy(msg, g_log_q[g_log_head], sizeof(msg));
        g_log_head = (uint8_t)((g_log_head + 1u) % PM_LOG_DEPTH);
        --g_log_count;
        __set_PRIMASK(irq);
        (void)usart_send(USART6, (const uint8_t *)msg, strlen(msg));
    }
}

static rm_err_t board_system_reset(void *hal_user)
{
    (void)hal_user;
    NVIC_SystemReset();
    return RM_OK;
}

static uint32_t board_irq_save(void *hal_user)
{
    uint32_t state = __get_PRIMASK();

    (void)hal_user;
    __disable_irq();
    return state;
}

static void board_irq_restore(void *hal_user, uint32_t state)
{
    (void)hal_user;
    __set_PRIMASK(state);
}

static rm_err_t board_test_exchange(const uint8_t *tx, size_t tx_len,
                                    uint8_t *rx, size_t rx_cap, size_t *rx_len,
                                    uint32_t timeout_ms, void *hal_user)
{
    uint32_t start = g_now_ms;
    size_t count = 0u;
    (void)hal_user;
    if (!tx || !rx || !rx_len || rx_cap < tx_len) {
        return RM_ERR_PARAM;
    }
    /* The USART6 ISR collects even the first byte while TX is in progress. */
    while (ring_read(&g_a5_ring, rx, rx_cap) != 0u) {
    }
    *rx_len = 0u;
    rm_err_t rc = usart_send(USART6, tx, tx_len);
    if (rc != RM_OK) {
        return rc;
    }
    while (count < tx_len && g_now_ms - start < timeout_ms) {
        count += ring_read(&g_a5_ring, rx + count, tx_len - count);
    }
    *rx_len = count;
    return count == tx_len ? RM_OK : RM_ERR_TIMEOUT;
}

static const pm_hal_ops_t k_ops = {
    .adc_scan_start = board_adc_start,
    .adc_scan_stop = board_adc_stop,
    .gpio_write = board_gpio_write,
    .gpio_read = board_gpio_read,
    .gpio_toggle = board_gpio_toggle,
    .exti_pending = board_exti_pending,
    .exti_clear = board_exti_clear,
    .exti_trigger = board_exti_trigger,
    .exti_enable = board_exti_enable,
    .can_send = board_can_send,
    .can_ext_send = board_can_ext_send,
    .frame_send = board_frame_send,
    .uart_send = board_uart_send,
    .env_get = board_env_get,
    .env_set = board_env_set,
    .env_erase = board_env_erase,
    .uid_read = board_uid_read,
    .rng = board_rng,
    .now_ms = board_now_ms,
    .delay_ms = board_delay_ms,
    .log = board_log,
    .system_reset = board_system_reset,
    .irq_save = board_irq_save,
    .irq_restore = board_irq_restore,
    .test_exchange = board_test_exchange,
};

/* ----------------------------------------------------------------------- */
/* Public board API                                                        */
/* ----------------------------------------------------------------------- */

static void board_vector_table(void)
{
    extern uint32_t g_pfnVectors[];

    SCB->VTOR = (uint32_t)(uintptr_t)g_pfnVectors;
    __DSB();
}

const pm_hal_t *pm_board_stm32f4_init(void)
{
    bool clock_ok;

    board_vector_table();
    board_safe_outputs_early();
    clock_ok = board_clock_168m();
    board_systick();
    board_gpio();
    board_uarts();
    board_exti();
    clock_ok = board_can() && clock_ok;
    board_adc_config();
    env_store_init();

    g_ready = clock_ok;
    g_hal.ops = &k_ops;
    g_hal.user = NULL;
    return &g_hal;
}

bool pm_board_stm32f4_ready(void)
{
    return g_ready;
}

void pm_board_stm32f4_bind_app(struct pm_app *app)
{
    g_uplink.route = pm_board_route_wire;
    g_app = app;
}

void pm_board_stm32f4_poll(struct pm_app *app)
{
    if (app != NULL) {
        g_app = app;
    }
    can_drain_rx(CAN1, PM_CAN_BUS_1);
    can_drain_rx(CAN2, PM_CAN_BUS_2);
    (void)pm_proto_poll_uplink(&g_uplink, &g_hal);
    board_log_drain();
}

void pm_board_stm32f4_receive_ack(const rm_frame_t *frame)
{
    pm_proto_handle_ack(&g_uplink, frame);
}

size_t pm_board_stm32f4_uart_read(uint8_t port, uint8_t *buf, size_t cap)
{
    pm_ring_t *ring = ring_for_port(port);

    if ((ring == NULL) || (buf == NULL)) {
        return 0u;
    }
    return ring_read(ring, buf, cap);
}

uint32_t pm_board_stm32f4_uart_drops(uint8_t port)
{
    pm_ring_t *ring = ring_for_port(port);

    return (ring == NULL) ? 0u : ring->drops;
}

void pm_board_stm32f4_stop(void)
{
    for (;;) {
        __WFI();
    }
}

