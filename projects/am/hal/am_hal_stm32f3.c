/*
 * AM board adapter: STM32F303CB reference layout, direct CMSIS/register
 * access (no STM32Cube HAL driver sources).
 *
 * The recovered hardware map and every inferred choice are documented in
 * am_board_stm32f3.h.  Summary of the implementation:
 *
 *   - HSE 8 MHz -> PLL x6 -> 48 MHz SYSCLK, APB1 /2 = 24 MHz for CAN1,
 *     flash 2 WS (the reference programs ACR=0x12), SysTick 1 ms.
 *   - CAN1 on PB8/PB9 AF9 with the three reference filters in FIFO0 and a
 *     software RX ring drained by am_board_stm32f3_can_read().  can_send is
 *     non-blocking: it claims a free TX mailbox and returns, which is safe
 *     in the ADC DMA ISR that emits the 0x100 telemetry frame.
 *   - ADC1..ADC4 continuous single-channel conversion driven into DMA1
 *     channels 1..4, 16-bit, memory increment, circular.  The transfer
 *     complete of channels 0+1 raises the "half" callback (logical armor
 *     channels 0..1) and channels 2+3 the "full" callback.
 *   - TIM3/TIM4 PWM, PSC=47 ARR=999 (1 kHz), duty as CCR permille.  Only
 *     PB5 (TIM3_CH2) and PB6 (TIM4_CH1) are muxed, matching the recovered
 *     pin init; the other compare channels stay programmable but unrouted.
 *   - Internal flash pages mapped to the external contract, halfword
 *     programming with PGERR/WRPERR checks, 2 KiB erases.
 *
 * All state is static; no heap.
 */

#include "am_board_stm32f3.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_app.h"

#include "stm32f303xc.h"

/* ----------------------------------------------------------------------- */
/* Constants                                                               */
/* ----------------------------------------------------------------------- */

#define AM_BOARD_SYSCLK 48000000u
/* APB1 = SYSCLK/2 = 24 MHz.  CAN BTR: prescaler 3 (BRP field 2), BS1 4 tq
 * (field 3), BS2 3 tq (field 2), SJW 1 tq (field 0):
 *   tq = 3 / 24 MHz = 125 ns, 8 tq per bit -> 1 Mbit/s, 62.5 % sample. */
#define AM_CAN_BTR_1M (2u | (3u << 16) | (2u << 20))
/* The ISR drains the 3-deep hardware FIFO immediately; this ring only
 * absorbs a main-loop stall.  16 maximum-length frames are ~2 ms of a
 * saturated 1 Mbit/s bus, and each slot is 16 bytes.  Keeping it small
 * protects the stack,
 * which shares the remaining RAM with the 29 KiB application image. */
#define AM_CAN_RX_RING 16u /* power of two */
#define AM_CAN_RX_MASK (AM_CAN_RX_RING - 1u)
#define AM_CAN_DEFAULT_TYPE 2u

#define AM_FLASH_PAGE_SIZE 0x800u
#define AM_FLASH_PROGRAM_GUARD 1000000u
#define AM_FLASH_ERASE_GUARD 0x01000000u
#define AM_FLASH_ERR_FLAGS (FLASH_SR_PGERR | FLASH_SR_WRPERR)
#define AM_FLASH_CLEAR_FLAGS (FLASH_SR_PGERR | FLASH_SR_WRPERR | FLASH_SR_EOP)

/* F303 default DMA request mapping: ADC1 -> DMA1 channel 1, ADC2 ->
 * DMA2 channel 1, ADC4 -> DMA2 channel 2, ADC3 -> DMA2 channel 5.
 * F303CB DMA has no CSELR; ADC2/4 use the default unless the bootloader set
 * SYSCFG_CFGR1.ADC24_DMA_RMP, which adc_clock_init clears. */

/* ----------------------------------------------------------------------- */
/* State                                                                   */
/* ----------------------------------------------------------------------- */

static volatile uint32_t g_now_ms;
static bool g_ready;
static am_hal_t g_hal;

/* ADC/DMA */
static am_hal_adc_half_cb_t g_adc_half_cb;
static am_hal_adc_full_cb_t g_adc_full_cb;
static void *g_adc_user;
static volatile bool g_adc_running;
static volatile uint32_t g_adc_done_mask;
static volatile bool g_adc_half_reported;
static volatile uint8_t g_adc_after_half; /* 2/3 completions since half */
static uint32_t g_adc_errors;

static rm_err_t board_adc_dma_stop(void *ctx);
static void board_delay_ms(uint32_t ms);

/* CAN */
typedef struct {
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
} am_can_rx_frame_t;

static am_can_rx_frame_t g_can_rx_ring[AM_CAN_RX_RING];
static volatile uint32_t g_can_rx_head;
static volatile uint32_t g_can_rx_tail;
static volatile uint32_t g_can_rx_drops;
static volatile uint32_t g_can_hw_overruns;
static volatile uint32_t g_can_errors;
static uint8_t g_can_robot_type = AM_CAN_DEFAULT_TYPE;
static struct am_app *g_bound_app;

/* ----------------------------------------------------------------------- */
/* Small helpers                                                           */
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

static bool wait_clear(volatile uint32_t *reg, uint32_t mask, uint32_t guard)
{
    while (((*reg) & mask) != 0u) {
        if (--guard == 0u) {
            return false;
        }
    }
    return true;
}

static void delay_loop(uint32_t count)
{
    while (count != 0u) {
        __NOP();
        --count;
    }
}

static void board_vector_table(void)
{
    extern uint32_t g_pfnVectors[];

    SCB->VTOR = (uint32_t)(uintptr_t)g_pfnVectors;
    __DSB();
}

/* ----------------------------------------------------------------------- */
/* Clock tree and time base                                                */
/* ----------------------------------------------------------------------- */

/* HSE 8 MHz -> PLL x6 -> 48 MHz.  On failure the board stays on HSI and
 * reports not ready; the caller programs safe outputs regardless. */
static bool board_clock_48m(void)
{
    uint32_t guard;

    RCC->CR |= RCC_CR_HSION;
    if (!wait_set(&RCC->CR, RCC_CR_HSIRDY, 1000000u)) {
        SystemCoreClock = 8000000u;
        return false;
    }
    /* Return to HSI before touching the PLL configuration. */
    RCC->CFGR &= ~RCC_CFGR_SW_Msk;
    guard = 1000000u;
    while (((RCC->CFGR & RCC_CFGR_SWS_Msk) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        SystemCoreClock = 8000000u;
        return false;
    }
    RCC->CR &= ~RCC_CR_PLLON;
    guard = 1000000u;
    while (((RCC->CR & RCC_CR_PLLRDY) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        SystemCoreClock = 8000000u;
        return false;
    }

    RCC->CR |= RCC_CR_HSEON;
    if (!wait_set(&RCC->CR, RCC_CR_HSERDY, 1000000u)) {
        SystemCoreClock = 8000000u;
        return false;
    }

    /* 2 wait states + prefetch, exactly the value the reference writes
     * (ACR = 0x12).  The CMSIS F3 header names the latency macros after the
     * field bit, so LATENCY_1 sets field value 2 (two wait states). */
    FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY_Msk) |
                 FLASH_ACR_LATENCY_1 | FLASH_ACR_PRFTBE;

    /* HSE /1 (CFGR2 PREDIV = 0), PLL source HSE, x6. */
    RCC->CFGR2 &= ~RCC_CFGR2_PREDIV_Msk;
    RCC->CFGR = (RCC->CFGR &
                 ~(RCC_CFGR_SW_Msk | RCC_CFGR_HPRE_Msk |
                   RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk |
                   RCC_CFGR_PLLSRC_Msk | RCC_CFGR_PLLXTPRE_Msk |
                   RCC_CFGR_PLLMUL_Msk)) |
                RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 |
                RCC_CFGR_PPRE2_DIV1 | RCC_CFGR_PLLSRC_HSE_PREDIV |
                RCC_CFGR_PLLXTPRE_HSE_PREDIV_DIV1 | RCC_CFGR_PLLMUL6;

    RCC->CR |= RCC_CR_PLLON;
    if (!wait_set(&RCC->CR, RCC_CR_PLLRDY, 1000000u)) {
        SystemCoreClock = 8000000u;
        return false;
    }

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_PLL;
    guard = 1000000u;
    while (((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) &&
           (--guard != 0u)) {
    }
    if (guard == 0u) {
        SystemCoreClock = 8000000u;
        return false;
    }

    SystemCoreClock = AM_BOARD_SYSCLK;
    return true;
}

static void board_systick(void)
{
    SysTick->LOAD = (SystemCoreClock / 1000u) - 1u;
    SysTick->VAL = 0u;
    NVIC_SetPriority(SysTick_IRQn, 0u);
    SysTick->CTRL = 0x7u; /* processor clock, interrupt, enable */
}

void SysTick_Handler(void)
{
    ++g_now_ms;
}

/* ----------------------------------------------------------------------- */
/* GPIO                                                                    */
/* ----------------------------------------------------------------------- */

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

static void board_gpio(void)
{
    RCC->AHBENR |= RCC_AHBENR_GPIOAEN | RCC_AHBENR_GPIOBEN |
                   RCC_AHBENR_GPIOCEN;
    (void)RCC->AHBENR;

    /* Safe levels before the pins become outputs: PA11/PA12 (fault) low,
     * PB5/PB6 (PWM) low, PA9 (reference board enable line) low. */
    GPIOA->BSRR = (1u << (11u + 16u)) | (1u << (12u + 16u)) |
                  (1u << (9u + 16u));
    GPIOB->BSRR = (1u << (5u + 16u)) | (1u << (6u + 16u));

    /* HardFault indicator pins: the reference flips PA11/PA12. */
    gpio_config(GPIOA, 11u, 1u, 0u, 0u);
    gpio_config(GPIOA, 12u, 1u, 0u, 0u);
    /* 0800BB34 drives PA9 low after configuring it as an output. */
    gpio_config(GPIOA, 9u, 1u, 0u, 0u);

    /* PWM: PB5 = TIM3_CH2, PB6 = TIM4_CH1, AF2 (0800A300). */
    gpio_config(GPIOB, 5u, 2u, 0u, 3u);
    gpio_config(GPIOB, 6u, 2u, 0u, 3u);
    gpio_af(GPIOB, 5u, 2u);
    gpio_af(GPIOB, 6u, 2u);

    /* CAN1: PB8 = RX, PB9 = TX, AF9, pull-up (0800A1D8). */
    gpio_config(GPIOB, 8u, 2u, 1u, 3u);
    gpio_config(GPIOB, 9u, 2u, 1u, 3u);
    gpio_af(GPIOB, 8u, 9u);
    gpio_af(GPIOB, 9u, 9u);

    /* ADC analog inputs (documented inferred pin choice, see the header):
     * ADC1_IN3 PA2, ADC2_IN3 PA6, ADC3_IN1 PB1, ADC4_IN3 PB12 (LQFP48;
     * PC2 is not bonded out). */
    gpio_config(GPIOA, 2u, 3u, 0u, 0u);
    gpio_config(GPIOA, 6u, 3u, 0u, 0u);
    gpio_config(GPIOB, 1u, 3u, 0u, 0u);
    gpio_config(GPIOB, 12u, 3u, 0u, 0u);
}

/* ----------------------------------------------------------------------- */
/* TIM3 / TIM4 PWM                                                         */
/* ----------------------------------------------------------------------- */

static void tim_pwm_init(TIM_TypeDef *tim)
{
    tim->CR1 = 0u;
    tim->PSC = 47u;    /* 48 MHz / (47 + 1) = 1 MHz counter clock */
    tim->ARR = 999u;   /* 1 kHz PWM period */
    tim->CCR1 = 0u;    /* safe state: all outputs low */
    tim->CCR2 = 0u;
    tim->CCR3 = 0u;
    tim->CCR4 = 0u;
    /* PWM mode 1 + preload on both compare units of each register. */
    tim->CCMR1 = 0x6868u;
    tim->CCMR2 = 0x6868u;
    tim->CCER = 0x1111u; /* CC1E..CC4E */
    tim->EGR = TIM_EGR_UG;
    tim->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
}

static void board_pwm(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN | RCC_APB1ENR_TIM4EN;
    (void)RCC->APB1ENR;
    tim_pwm_init(TIM3);
    tim_pwm_init(TIM4);
}

static rm_err_t board_pwm_set(void *ctx, uint8_t timer, uint8_t channel,
                              uint16_t permille)
{
    TIM_TypeDef *tim;

    (void)ctx;
    if ((timer != 3u) && (timer != 4u)) {
        return RM_ERR_PARAM;
    }
    if ((channel < 1u) || (channel > 4u) || (permille > 1000u)) {
        return RM_ERR_PARAM;
    }
    tim = (timer == 3u) ? TIM3 : TIM4;
    switch (channel) {
    case 1u:
        tim->CCR1 = permille;
        break;
    case 2u:
        tim->CCR2 = permille;
        break;
    case 3u:
        tim->CCR3 = permille;
        break;
    default:
        tim->CCR4 = permille;
        break;
    }
    return RM_OK;
}

/* PWM does not use the timer interrupts; the strong vectors below keep the
 * used peripherals off the startup Default_Handler.  They only acknowledge
 * a spurious update event. */
void TIM3_IRQHandler(void)
{
    TIM3->SR = ~TIM_SR_UIF;
}

void TIM4_IRQHandler(void)
{
    TIM4->SR = ~TIM_SR_UIF;
}

/* ----------------------------------------------------------------------- */
/* ADC1..ADC4 + default DMA1/DMA2 request channels                         */
/* ----------------------------------------------------------------------- */

static ADC_TypeDef *const k_adc[4] = {ADC1, ADC2, ADC3, ADC4};
/* F303 default request mapping: ADC1 -> DMA1_CH1, ADC2 -> DMA2_CH1,
 * ADC4 -> DMA2_CH2, ADC3 -> DMA2_CH5. */
static DMA_Channel_TypeDef *const k_dma_ch[4] = {
    DMA1_Channel1, DMA2_Channel1, DMA2_Channel5, DMA2_Channel2};
static const uint8_t k_dma_ch_index[4] = {1u, 1u, 5u, 2u};
static const bool k_dma_is_dma2[4] = {false, true, true, true};
/* Recovered regular channel number per instance (0800BB34). */
static const uint8_t k_adc_channel[4] = {3u, 3u, 1u, 3u};

static DMA_TypeDef *dma_base_for(size_t i)
{
    return k_dma_is_dma2[i] ? DMA2 : DMA1;
}

static uint32_t dma_shift_for(size_t i)
{
    return ((uint32_t)k_dma_ch_index[i] - 1u) * 4u;
}

static void adc_clock_init(void)
{
    RCC->AHBENR |= RCC_AHBENR_ADC12EN | RCC_AHBENR_ADC34EN |
                   RCC_AHBENR_DMA1EN | RCC_AHBENR_DMA2EN;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    (void)RCC->AHBENR;
    (void)RCC->APB2ENR;
    /* A bootloader may have remapped ADC2/4 to DMA2 channels 3/4. */
    SYSCFG->CFGR1 &= ~SYSCFG_CFGR1_ADC24_DMA_RMP;
    RCC->CFGR2 = (RCC->CFGR2 &
                  ~(RCC_CFGR2_ADCPRE12_Msk | RCC_CFGR2_ADCPRE34_Msk)) |
                 RCC_CFGR2_ADCPRE12_DIV1 | RCC_CFGR2_ADCPRE34_DIV1;
    (void)RCC->CFGR2;
    ADC12_COMMON->CCR = 0u; /* independent mode, no sampling delay */
    ADC34_COMMON->CCR = 0u;
}

static bool adc_instance_init(ADC_TypeDef *adc, uint8_t channel)
{
    uint32_t guard;

    /* The ADC must be disabled before the regulator/calibration sequence. */
    if ((adc->CR & ADC_CR_ADEN) != 0u) {
        adc->CR |= ADC_CR_ADDIS;
        if (!wait_clear(&adc->CR, ADC_CR_ADEN, 1000000u)) {
            return false;
        }
    }

    adc->CR &= ~(ADC_CR_ADVREGEN_Msk | ADC_CR_ADCALDIF);
    adc->CR |= ADC_CR_ADVREGEN_0;
    delay_loop(2000u); /* > 10 us regulator startup at 48 MHz */

    adc->CR |= ADC_CR_ADCAL;
    guard = 1000000u;
    while (((adc->CR & ADC_CR_ADCAL) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }

    /* 12-bit, right aligned, single channel, continuous conversion, DMA
     * circular request mode.  Sample time 0 (1.5 cycles) matches the
     * recovered ADC_RegularChannelConfig(..., sample_time = 0). */
    adc->CFGR = ADC_CFGR_DMAEN | ADC_CFGR_DMACFG | ADC_CFGR_CONT;
    adc->SMPR1 = 0u;
    adc->SMPR2 = 0u;
    adc->SQR1 = ((uint32_t)channel & 0x1Fu) << ADC_SQR1_SQ1_Pos;
    adc->SQR2 = 0u;
    adc->SQR3 = 0u;
    adc->SQR4 = 0u;

    adc->ISR = ADC_ISR_ADRDY; /* clear a stale ready flag */
    adc->CR |= ADC_CR_ADEN;
    guard = 1000000u;
    while (((adc->ISR & ADC_ISR_ADRDY) == 0u) && (--guard != 0u)) {
    }
    return (guard != 0u);
}

static bool board_adc_init(void)
{
    size_t i;
    bool ok = true;

    adc_clock_init();
    for (i = 0u; i < 4u; ++i) {
        if (!adc_instance_init(k_adc[i], k_adc_channel[i])) {
            ok = false;
        }
    }
    return ok;
}

static void dma_channel_disable(DMA_Channel_TypeDef *dma)
{
    dma->CCR &= ~DMA_CCR_EN;
    (void)wait_clear(&dma->CCR, DMA_CCR_EN, 1000000u);
}

static rm_err_t board_adc_dma_start(void *ctx, uint16_t *buf,
                                    size_t samples_per_ch,
                                    am_hal_adc_half_cb_t half_cb,
                                    am_hal_adc_full_cb_t full_cb,
                                    void *cb_user)
{
    size_t i;

    (void)ctx;
    if ((buf == NULL) || (samples_per_ch == 0u) ||
        (samples_per_ch > 0xFFFFu)) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < 4u; ++i) {
        if ((k_adc[i]->CR & ADC_CR_ADEN) == 0u) {
            return RM_ERR_HW;
        }
    }

    (void)board_adc_dma_stop(ctx);

    g_adc_half_cb = half_cb;
    g_adc_full_cb = full_cb;
    g_adc_user = cb_user;
    g_adc_done_mask = 0u;
    g_adc_half_reported = false;
    g_adc_after_half = 0u;
    g_adc_errors = 0u;

    DMA1->IFCR = 0xFFFFFFFFu;
    DMA2->IFCR = 0xFFFFFFFFu;

    /* Configure and arm all four channels before starting conversions. */
    for (i = 0u; i < 4u; ++i) {
        DMA_Channel_TypeDef *dma = k_dma_ch[i];

        dma_channel_disable(dma);
        dma->CPAR = (uint32_t)(uintptr_t)&k_adc[i]->DR;
        dma->CMAR = (uint32_t)(uintptr_t)&buf[i * samples_per_ch];
        dma->CNDTR = (uint32_t)samples_per_ch;
        dma->CCR = DMA_CCR_MSIZE_0 | DMA_CCR_PSIZE_0 | DMA_CCR_MINC |
                   DMA_CCR_CIRC | DMA_CCR_TCIE | DMA_CCR_PL_1;
    }
    for (i = 0u; i < 4u; ++i) {
        k_dma_ch[i]->CCR |= DMA_CCR_EN;
    }

    g_adc_running = true;
    for (i = 0u; i < 4u; ++i) {
        /* A stale overrun flag would block the new sequence. */
        k_adc[i]->ISR = ADC_ISR_OVR;
        k_adc[i]->CR |= ADC_CR_ADSTART;
    }
    return RM_OK;
}

static rm_err_t board_adc_dma_stop(void *ctx)
{
    size_t i;

    (void)ctx;
    for (i = 0u; i < 4u; ++i) {
        if ((k_adc[i]->CR & ADC_CR_ADSTART) != 0u) {
            k_adc[i]->CR |= ADC_CR_ADSTP;
            (void)wait_clear(&k_adc[i]->CR, ADC_CR_ADSTART, 1000000u);
        }
    }
    for (i = 0u; i < 4u; ++i) {
        dma_channel_disable(k_dma_ch[i]);
    }
    DMA1->IFCR = 0xFFFFFFFFu;
    DMA2->IFCR = 0xFFFFFFFFu;
    g_adc_running = false;
    g_adc_done_mask = 0u;
    g_adc_half_reported = false;
    g_adc_after_half = 0u;
    g_adc_half_cb = NULL;
    g_adc_full_cb = NULL;
    g_adc_user = NULL;
    return RM_OK;
}

/* Channels 0/1 form the logical "first half" of the armor buffer (the app's
 * half callback), channels 2/3 the "second half" (full callback).  Each ADC
 * has its own DMA channel/base; invoke this with the ADC index. */
static void board_adc_dma_irq(size_t idx)
{
    DMA_TypeDef *base = dma_base_for(idx);
    uint32_t shift = dma_shift_for(idx);
    uint32_t tc_bit = 1u << (shift + 1u);
    uint32_t te_bit = 1u << (shift + 3u);
    uint32_t flags = base->ISR & (tc_bit | te_bit);

    /* Clear only the per-channel TC/TE bits observed in this snapshot.
     * Writing CGIF would clear a transfer that completed between the read
     * and the write. */
    base->IFCR = flags;
    if (!g_adc_running) {
        return;
    }
    if ((flags & tc_bit) != 0u) {
        g_adc_done_mask |= 1u << idx;
        if (g_adc_half_reported && (idx >= 2u)) {
            g_adc_after_half |= (uint8_t)(1u << idx);
        }
    }
    if ((flags & te_bit) != 0u) {
        ++g_adc_errors;
    }

    /* The four ADCs use independent DMA channels, so completion of the 2/3
     * pair does not by itself prove that 0/1 holds a sample from the same
     * window.  Report the half window once, then fire the full callback only
     * after a 2/3 completion that follows it; a 2/3 completion arriving
     * first is discarded and retried on the next window.  The app's
     * four-channel self-sample therefore never reads stale channels. */
    if ((g_adc_done_mask & 0x3u) == 0x3u) {
        if (!g_adc_half_reported) {
            am_hal_adc_half_cb_t cb = g_adc_half_cb;
            void *user = g_adc_user;

            g_adc_half_reported = true;
            __DMB();
            if (cb != NULL) {
                cb(user);
            }
        }
    }
    if ((g_adc_after_half & 0xCu) == 0xCu) {
        am_hal_adc_full_cb_t cb = g_adc_full_cb;
        void *user = g_adc_user;

        g_adc_done_mask &= ~0xFu;
        g_adc_after_half = 0u;
        g_adc_half_reported = false;
        __DMB();
        if (cb != NULL) {
            cb(user);
        }
    }
}

void DMA1_Channel1_IRQHandler(void)
{
    board_adc_dma_irq(0u);
}

void DMA2_Channel1_IRQHandler(void)
{
    board_adc_dma_irq(1u);
}

void DMA2_Channel5_IRQHandler(void)
{
    board_adc_dma_irq(2u);
}

void DMA2_Channel2_IRQHandler(void)
{
    board_adc_dma_irq(3u);
}

static void board_adc_nvic(void)
{
    NVIC_SetPriority(DMA1_Channel1_IRQn, 1u);
    NVIC_SetPriority(DMA2_Channel1_IRQn, 1u);
    NVIC_SetPriority(DMA2_Channel5_IRQn, 1u);
    NVIC_SetPriority(DMA2_Channel2_IRQn, 1u);
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    NVIC_EnableIRQ(DMA2_Channel1_IRQn);
    NVIC_EnableIRQ(DMA2_Channel5_IRQn);
    NVIC_EnableIRQ(DMA2_Channel2_IRQn);
}

/* ----------------------------------------------------------------------- */
/* CAN1                                                                    */
/* ----------------------------------------------------------------------- */

static bool can_enter_init(void)
{
    /* bxCAN leaves reset in Sleep mode; clear SLEEP and wait for SLAK
     * before requesting initialization, otherwise INAK never sets. */
    CAN->MCR &= ~CAN_MCR_SLEEP;
    if (!wait_clear(&CAN->MSR, CAN_MSR_SLAK, 1000000u)) {
        return false;
    }
    CAN->MCR |= CAN_MCR_INRQ;
    return wait_set(&CAN->MSR, CAN_MSR_INAK, 1000000u);
}

static bool can_leave_init(void)
{
    CAN->MCR &= ~CAN_MCR_INRQ;
    return wait_clear(&CAN->MSR, CAN_MSR_INAK, 1000000u);
}

/* Reference filters 080065E6/0800674C: three 32-bit identifier-LIST banks,
 * each holding two exact standard IDs:
 *   bank0 {0x140+group, 0x0FE}   bank1 {0x250, 0x150}
 *   bank2 {0x240+group, 0x350}
 * The 0x1FC0/0x2A00/0x6A00 words are the second ID (0xFE<<5, 0x150<<5,
 * 0x350<<5), not masks; FM1R must be set for list mode.  Must be called
 * with the filter bank in init mode. */
static void can_program_filters(uint8_t group)
{
    uint32_t grp = (uint32_t)group;
    uint32_t banks = 0x7u;

    CAN->FMR |= CAN_FMR_FINIT;
    CAN->FA1R &= ~banks;
    CAN->FM1R |= banks;  /* identifier-list mode */
    CAN->FS1R |= banks;  /* 32-bit scale */
    CAN->FFA1R &= ~banks; /* FIFO0 */

    CAN->sFilterRegister[0].FR1 = ((0x140u + grp) << 5) << 16;
    CAN->sFilterRegister[0].FR2 = (0x0FEu << 5) << 16;
    CAN->sFilterRegister[1].FR1 = (0x250u << 5) << 16;
    CAN->sFilterRegister[1].FR2 = (0x150u << 5) << 16;
    CAN->sFilterRegister[2].FR1 = ((0x240u + grp) << 5) << 16;
    CAN->sFilterRegister[2].FR2 = (0x350u << 5) << 16;

    CAN->FA1R |= banks;
    CAN->FMR &= ~CAN_FMR_FINIT;
}

static bool board_can_filters(uint8_t robot_type)
{
    if (!can_enter_init()) {
        ++g_can_errors;
        return false;
    }
    can_program_filters(robot_type);
    if (!can_leave_init()) {
        ++g_can_errors;
        return false;
    }
    g_can_robot_type = robot_type;
    return true;
}

static bool board_can_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_CANEN;
    (void)RCC->APB1ENR;

    if (!can_enter_init()) {
        return false;
    }
    CAN->IER = 0u;
    CAN->MCR |= CAN_MCR_ABOM;      /* recover from bus-off automatically */
    CAN->MCR |= CAN_MCR_TXFP;      /* chronological fragment transmission */
    CAN->MCR &= ~CAN_MCR_NART;     /* automatic retransmission */
    CAN->BTR = AM_CAN_BTR_1M;
    can_program_filters(AM_CAN_DEFAULT_TYPE);
    if (!can_leave_init()) {
        return false;
    }
    g_can_robot_type = AM_CAN_DEFAULT_TYPE;
    return true;
}

static void can_rx_push(uint32_t id, const uint8_t *data, uint8_t len)
{
    uint32_t next = (g_can_rx_head + 1u) & AM_CAN_RX_MASK;

    if (next == g_can_rx_tail) {
        ++g_can_rx_drops;
        return;
    }
    g_can_rx_ring[g_can_rx_head].id = id;
    g_can_rx_ring[g_can_rx_head].len = len;
    if (len != 0u) {
        memcpy(g_can_rx_ring[g_can_rx_head].data, data, len);
    }
    __DMB();
    g_can_rx_head = next;
}

void USB_LP_CAN_RX0_IRQHandler(void)
{
    while ((CAN->RF0R & CAN_RF0R_FMP0) != 0u) {
        uint32_t rir = CAN->sFIFOMailBox[0].RIR;
        uint32_t rdtr = CAN->sFIFOMailBox[0].RDTR;
        uint32_t rdlr = CAN->sFIFOMailBox[0].RDLR;
        uint32_t rdhr = CAN->sFIFOMailBox[0].RDHR;
        uint32_t id;
        uint8_t dlc;
        uint8_t data[8];

        if ((rir & CAN_RI0R_IDE) != 0u) {
            id = (rir >> 3) & 0x1FFFFFFFu;
        } else {
            id = (rir >> CAN_RI0R_STID_Pos) & 0x7FFu;
        }
        dlc = (uint8_t)(rdtr & CAN_RDT0R_DLC);
        if (dlc > 8u) {
            dlc = 8u;
        }
        data[0] = (uint8_t)rdlr;
        data[1] = (uint8_t)(rdlr >> 8);
        data[2] = (uint8_t)(rdlr >> 16);
        data[3] = (uint8_t)(rdlr >> 24);
        data[4] = (uint8_t)rdhr;
        data[5] = (uint8_t)(rdhr >> 8);
        data[6] = (uint8_t)(rdhr >> 16);
        data[7] = (uint8_t)(rdhr >> 24);
        CAN->RF0R |= CAN_RF0R_RFOM0;
        can_rx_push(id, data, dlc);
    }
    if ((CAN->RF0R & CAN_RF0R_FOVR0) != 0u) {
        ++g_can_hw_overruns;
        CAN->RF0R = CAN_RF0R_FOVR0;
    }
}

/* TX vector stays strong; SCE matches the reference: handler installed,
 * interrupt source not enabled. */
void USB_HP_CAN_TX_IRQHandler(void)
{
}

void CAN_SCE_IRQHandler(void)
{
    uint32_t esr = CAN->ESR;
    uint32_t msr = CAN->MSR;

    if ((esr & 0x00000070u) != 0u) { /* LEC */
        ++g_can_errors;
    }
    if ((esr & (CAN_ESR_BOFF | CAN_ESR_EPVF | CAN_ESR_EWGF |
                CAN_ESR_LEC)) != 0u) {
        if (g_bound_app != NULL) {
            am_app_handle_can_sce(g_bound_app);
        }
    }
    (void)msr; /* reading ESR then MSR acknowledges the SCE request */
}

static rm_err_t board_can_send(void *ctx, uint32_t id, const uint8_t *data,
                               size_t len)
{
    uint32_t mailbox;
    uint32_t primask;
    uint32_t tsr;
    uint32_t tdlr;
    uint32_t tdhr;

    (void)ctx;
    if ((id > 0x1FFFFFFFu) || (len > 8u) ||
        ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }

    tdlr = ((len > 0u) ? (uint32_t)data[0] : 0u) |
           ((len > 1u) ? ((uint32_t)data[1] << 8) : 0u) |
           ((len > 2u) ? ((uint32_t)data[2] << 16) : 0u) |
           ((len > 3u) ? ((uint32_t)data[3] << 24) : 0u);
    tdhr = ((len > 4u) ? (uint32_t)data[4] : 0u) |
           ((len > 5u) ? ((uint32_t)data[5] << 8) : 0u) |
           ((len > 6u) ? ((uint32_t)data[6] << 16) : 0u) |
           ((len > 7u) ? ((uint32_t)data[7] << 24) : 0u);

    /* Claim a mailbox and start the request under a short critical section;
     * the completion is not polled, so this is safe from the ADC DMA ISR. */
    primask = __get_PRIMASK();
    __disable_irq();
    tsr = CAN->TSR;
    if ((tsr & CAN_TSR_TME0) != 0u) {
        mailbox = 0u;
    } else if ((tsr & CAN_TSR_TME1) != 0u) {
        mailbox = 1u;
    } else if ((tsr & CAN_TSR_TME2) != 0u) {
        mailbox = 2u;
    } else {
        __set_PRIMASK(primask);
        return RM_ERR_BUSY;
    }
    /* Clear a stale completion flag for this mailbox. */
    CAN->TSR = CAN_TSR_RQCP0 << (8u * mailbox);
    CAN->sTxMailBox[mailbox].TIR = (id > 0x7FFu)
                                       ? ((id << 3) | CAN_TI0R_IDE)
                                       : ((id & 0x7FFu) << CAN_TI0R_STID_Pos);
    CAN->sTxMailBox[mailbox].TDTR = (uint32_t)len;
    CAN->sTxMailBox[mailbox].TDLR = tdlr;
    CAN->sTxMailBox[mailbox].TDHR = tdhr;
    CAN->sTxMailBox[mailbox].TIR |= CAN_TI0R_TXRQ;
    __set_PRIMASK(primask);
    return RM_OK;
}

bool am_board_stm32f3_can_read(uint32_t *id, uint8_t data[8], uint8_t *len)
{
    uint32_t tail = g_can_rx_tail;
    const am_can_rx_frame_t *frame;

    if ((id == NULL) || (data == NULL) || (len == NULL)) {
        return false;
    }
    __DMB();
    if (tail == g_can_rx_head) {
        return false;
    }
    frame = &g_can_rx_ring[tail];
    *id = frame->id;
    *len = frame->len;
    if (frame->len != 0u) {
        memcpy(data, frame->data, frame->len);
    }
    g_can_rx_tail = (tail + 1u) & AM_CAN_RX_MASK;
    return true;
}

uint32_t am_board_stm32f3_can_rx_drops(void)
{
    return g_can_rx_drops;
}

uint32_t am_board_stm32f3_can_errors(void)
{
    return g_can_errors;
}

/* ----------------------------------------------------------------------- */
/* Internal flash                                                          */
/* ----------------------------------------------------------------------- */

typedef struct {
    uint32_t base;
    uint32_t size;
} am_flash_map_t;

static const am_flash_map_t k_flash_map[AM_FLASH_PAGE_COUNT] = {
    {0x0801E000u, 0x4Cu},  /* factory */
    {0x0801F800u, 0xE0u},  /* user */
    /* Bootloader hand-off block.  It sits in the last 2 KiB page of the
     * 20 KiB bootloader region (0x08004800..0x08004FFF); the AM app only
     * reads it, so erase/write are exposed for the HAL contract but are not
     * used by any normal path. */
    {0x08004800u, 0x2Cu},
    {0x0801F000u, 0xE0u},  /* spare 2 KiB page: user backup */
};

static void flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = 0x45670123u;
        FLASH->KEYR = 0xCDEF89ABu;
    }
}

static void flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

static void flash_clear_errors(void)
{
    FLASH->SR = AM_FLASH_CLEAR_FLAGS;
}

static bool flash_wait_idle(uint32_t guard)
{
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
        if (--guard == 0u) {
            return false;
        }
    }
    return true;
}

/* Halfword programming (F303 requires 16-bit writes).  An odd tail byte is
 * padded with 0xFF, i.e. an erased halfword. */
static bool flash_program(uint32_t addr, const uint8_t *src, size_t len)
{
    bool ok = true;
    size_t i;

    if (len == 0u) {
        return true;
    }
    if (((addr & 1u) != 0u) || (src == NULL)) {
        return false;
    }

    flash_unlock();
    flash_clear_errors();
    FLASH->CR |= FLASH_CR_PG;
    for (i = 0u; i < len; i += 2u) {
        uint32_t half = (uint32_t)src[i];

        if ((i + 1u) < len) {
            half |= (uint32_t)src[i + 1u] << 8;
        } else {
            half |= 0xFF00u;
        }
        *(volatile uint16_t *)(uintptr_t)(addr + i) = (uint16_t)half;
        if (!flash_wait_idle(AM_FLASH_PROGRAM_GUARD)) {
            ok = false;
            break;
        }
        if ((FLASH->SR & AM_FLASH_ERR_FLAGS) != 0u) {
            ok = false;
            break;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;
    flash_clear_errors();
    flash_lock();
    return ok;
}

static bool flash_erase(uint32_t page_addr)
{
    bool ok;

    flash_unlock();
    flash_clear_errors();
    FLASH->CR |= FLASH_CR_PER;
    FLASH->AR = page_addr;
    FLASH->CR |= FLASH_CR_STRT;
    ok = flash_wait_idle(AM_FLASH_ERASE_GUARD);
    if (ok) {
        ok = (FLASH->SR & AM_FLASH_ERR_FLAGS) == 0u;
    }
    FLASH->CR &= ~FLASH_CR_PER;
    flash_clear_errors();
    flash_lock();
    return ok;
}

static bool flash_page_lookup(am_flash_page_t page, uint32_t *base,
                              uint32_t *size)
{
    if ((uint32_t)page >= (uint32_t)AM_FLASH_PAGE_COUNT) {
        return false;
    }
    *base = k_flash_map[(uint32_t)page].base;
    *size = k_flash_map[(uint32_t)page].size;
    return true;
}

static rm_err_t board_flash_read(void *ctx, am_flash_page_t page,
                                 uint32_t offset, void *buf, size_t len)
{
    uint32_t base;
    uint32_t size;

    (void)ctx;
    if ((buf == NULL) || !flash_page_lookup(page, &base, &size)) {
        return RM_ERR_PARAM;
    }
    if ((offset > size) || (len > (size_t)(size - offset))) {
        return RM_ERR_LEN;
    }
    memcpy(buf, (const void *)(uintptr_t)(base + offset), len);
    return RM_OK;
}

static rm_err_t board_flash_write(void *ctx, am_flash_page_t page,
                                  const void *data, size_t len)
{
    uint32_t base;
    uint32_t size;

    (void)ctx;
    if ((data == NULL) || !flash_page_lookup(page, &base, &size)) {
        return RM_ERR_PARAM;
    }
    if (len > (size_t)size) {
        return RM_ERR_LEN;
    }
    if (len == 0u) {
        return RM_OK;
    }
    if (!flash_erase(base)) {
        return RM_ERR_IO;
    }
    return flash_program(base, (const uint8_t *)data, len) ? RM_OK
                                                           : RM_ERR_IO;
}

static rm_err_t board_flash_erase(void *ctx, am_flash_page_t page)
{
    uint32_t base;
    uint32_t size;

    (void)ctx;
    if (!flash_page_lookup(page, &base, &size)) {
        return RM_ERR_PARAM;
    }
    (void)size;
    return flash_erase(base) ? RM_OK : RM_ERR_IO;
}

static rm_err_t board_flash_write_at(void *ctx, am_flash_page_t page,
                                     uint32_t offset, const void *data,
                                     size_t len)
{
    uint32_t base;
    uint32_t size;

    (void)ctx;
    if ((data == NULL) || !flash_page_lookup(page, &base, &size)) {
        return RM_ERR_PARAM;
    }
    if ((offset > size) || (len > (size_t)(size - offset))) {
        return RM_ERR_LEN;
    }
    if (((offset & 1u) != 0u) || (len == 0u)) {
        /* Staged writes are halfword aligned; a zero-length write is a
         * no-op rather than a parameter error. */
        return (len == 0u) ? RM_OK : RM_ERR_PARAM;
    }
    return flash_program(base + offset, (const uint8_t *)data, len) ? RM_OK
                                                                    : RM_ERR_IO;
}

/* ----------------------------------------------------------------------- */
/* Platform services                                                       */
/* ----------------------------------------------------------------------- */

static uint32_t board_now_ms(void *ctx)
{
    (void)ctx;
    return g_now_ms;
}

static void board_delay_ms(uint32_t ms)
{
    uint32_t start = g_now_ms;
    uint32_t limit = (ms > 60000u) ? 60000u : ms;
    uint32_t spins = 0u;

    while ((uint32_t)(g_now_ms - start) < limit) {
        /* Bounded fallback when interrupts are masked: SysTick would never
         * advance, so do not hang the caller forever. */
        if (++spins > 200000000u) {
            break;
        }
    }
}

static rm_err_t board_uid_read(void *ctx, uint8_t uid[12])
{
    (void)ctx;
    if (uid == NULL) {
        return RM_ERR_PARAM;
    }
    memcpy(uid, (const void *)(uintptr_t)0x1FFFF7ACu, 12u);
    return RM_OK;
}

static void board_system_reset(void *ctx)
{
    (void)ctx;
    NVIC_SystemReset();
}

/* The reference HardFault handler flashes PA11/PA12. */
void HardFault_Handler(void)
{
    for (;;) {
        GPIOA->BSRR = (1u << 11) | (1u << 12);
        delay_loop(500000u);
        GPIOA->BSRR = (1u << (11u + 16u)) | (1u << (12u + 16u));
        delay_loop(500000u);
    }
}

static void board_fault_indicate(void *ctx, bool active)
{
    (void)ctx;
    if (active) {
        GPIOA->BSRR = (1u << 11) | (1u << 12);
    } else {
        GPIOA->BSRR = (1u << (11u + 16u)) | (1u << (12u + 16u));
    }
}

/*
 * The reference repairs option byte 0xBB when the 0x08004800 boot hand-off
 * block fails its magic check (0800B46C).  Programming option bytes from
 * the application can leave the part unconnectable if the sequence is
 * interrupted, and this build does not know the reference's exact option
 * value.  Report RM_ERR_UNSUPPORTED instead of pretending the repair ran:
 * the caller records boot_ok=false and startup continues, so HIL sees the
 * real state without touching OPTKEYR/OPTER.
 */
static rm_err_t board_option_byte_repair(void *ctx)
{
    (void)ctx;
    return RM_ERR_UNSUPPORTED;
}

/* ----------------------------------------------------------------------- */
/* Public board API                                                        */
/* ----------------------------------------------------------------------- */

const am_hal_t *am_board_stm32f3_init(void)
{
    bool clock_ok;
    bool adc_ok;
    bool can_ok;

    board_vector_table();
    clock_ok = board_clock_48m();
    board_systick();
    board_delay_ms(1u); /* bounded settle; the 1 ms time base is live now */
    board_gpio(); /* safe levels, PWM/CAN/ADC pin mux */
    board_pwm();
    if (clock_ok) {
        adc_ok = board_adc_init();
        can_ok = board_can_init();
        board_adc_nvic();
    } else {
        adc_ok = false;
        can_ok = false;
    }

    memset(&g_hal, 0, sizeof(g_hal));
    g_hal.ctx = NULL;
    g_hal.now_ms = board_now_ms;
    g_hal.adc_dma_start = board_adc_dma_start;
    g_hal.adc_dma_stop = board_adc_dma_stop;
    g_hal.tim_pwm_set_duty = board_pwm_set;
    g_hal.can_send = board_can_send;
    g_hal.flash_read_page = board_flash_read;
    g_hal.flash_write_page = board_flash_write;
    g_hal.flash_erase_page = board_flash_erase;
    g_hal.flash_write_page_at = board_flash_write_at;
    g_hal.uid_read = board_uid_read;
    g_hal.system_reset = board_system_reset;
    g_hal.fault_indicate = board_fault_indicate;
    g_hal.option_byte_repair = board_option_byte_repair;

    g_ready = clock_ok && adc_ok && can_ok;
    return &g_hal;
}

bool am_board_stm32f3_ready(void)
{
    return g_ready;
}

bool am_board_stm32f3_bind_app(struct am_app *app)
{
    uint8_t group = AM_CAN_DEFAULT_TYPE;

    g_bound_app = app;
    if (app != NULL) {
        group = app->params.record.group;
    }
    if (group != g_can_robot_type) {
        if (!board_can_filters(group)) {
            return false; /* keep the old cached group for a retry */
        }
    }
    /* Reference enables only FMPIE0; the SCE vector is installed but its
     * interrupt source stays disabled, so the handler below is dormant. */
    CAN->IER |= CAN_IER_FMPIE0;
    /* The RX ISR only copies a 16-byte frame into the software ring.  Give
     * it priority 0 so it can preempt the longer ADC DMA callbacks (1) and
     * keep the 3-deep hardware FIFO from overrunning. */
    NVIC_SetPriority(USB_LP_CAN_RX0_IRQn, 0u);
    NVIC_EnableIRQ(USB_LP_CAN_RX0_IRQn);
    return true;
}
