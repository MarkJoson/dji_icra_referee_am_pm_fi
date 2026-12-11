#include "fi_board_stm32f0.h"

#include "fi/fi_app.h"
#include "stm32_constants.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "stm32f0xx.h"
#include "stm32f0xx_ll_bus.h"
#include "stm32f0xx_ll_gpio.h"
#include "stm32f0xx_ll_rcc.h"
#include "stm32f0xx_ll_spi.h"
#include "stm32f0xx_ll_system.h"
#include "stm32f0xx_ll_utils.h"

#define FI_SPI_GUARD 1000000u

#define FI_BOARD_FLASH_BASE 0x08003800u
#define FI_BOARD_FLASH_SPAN 0x0800u
#define FI_BOARD_FLASH_PAGE FLASH_PAGE_SIZE

static volatile uint32_t g_now_ms;
static fi_hal_t g_hal;
static fi_app_t *g_app;
static bool g_board_ok;
static rm_err_t g_last_rx_error = RM_OK;

void SysTick_Handler(void)
{
    ++g_now_ms;
}

void EXTI4_15_IRQHandler(void)
{
    if ((EXTI->PR & EXTI_PR_PR9) != 0u) {
        EXTI->PR = EXTI_PR_PR9;
        if (g_app != NULL) {
            fi_rfid_notify_irq(&g_app->rfid, g_now_ms);
        }
    }
}

static rm_err_t b_spi(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    size_t i;

    (void)ctx;
    for (i = 0u; i < len; ++i) {
        uint32_t guard = FI_SPI_GUARD;

        while ((LL_SPI_IsActiveFlag_TXE(SPI1) == 0u) && (--guard != 0u)) {
        }
        if (guard == 0u) {
            return RM_ERR_TIMEOUT;
        }
        LL_SPI_TransmitData8(SPI1, (tx != NULL) ? tx[i] : 0xFFu);
        guard = FI_SPI_GUARD;
        while ((LL_SPI_IsActiveFlag_RXNE(SPI1) == 0u) && (--guard != 0u)) {
        }
        if (guard == 0u) {
            return RM_ERR_TIMEOUT;
        }
        /* Always drain DR: a write-only transfer must not leave stale RX
         * bytes to corrupt the next register read. */
        {
            uint8_t value = LL_SPI_ReceiveData8(SPI1);
            if (rx != NULL) {
                rx[i] = value;
            }
        }
    }
    return RM_OK;
}

static void b_cs_assert(void *ctx)
{
    (void)ctx;
    LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_4);
}

static void b_cs_release(void *ctx)
{
    (void)ctx;
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_4);
}

static void b_reset(void *ctx, bool asserted)
{
    (void)ctx;
    if (asserted) {
        LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_2);
    } else {
        LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_2);
    }
}

static void b_delay(void *ctx, uint32_t ms)
{
    uint32_t start = g_now_ms;
    (void)ctx;
    while ((g_now_ms - start) < ms) {
    }
}

static uint32_t b_now(void *ctx)
{
    (void)ctx;
    return g_now_ms;
}

static rm_err_t b_gpio(void *ctx, uint8_t port, uint16_t pins, bool high)
{
    GPIO_TypeDef *gpio = (port == FI_HAL_GPIOA) ? GPIOA : GPIOB;
    (void)ctx;
    if (high) {
        LL_GPIO_SetOutputPin(gpio, pins);
    } else {
        LL_GPIO_ResetOutputPin(gpio, pins);
    }
    return RM_OK;
}

static rm_err_t b_can_send(void *ctx, uint32_t id, const uint8_t *data,
                           uint8_t len)
{
    uint32_t mailbox;
    uint8_t frame[8] = {0u};
    (void)ctx;
    if ((data == NULL) || (len > 8u)) {
        return RM_ERR_PARAM;
    }
    if (len != 0u) {
        memcpy(frame, data, len);
    }
    for (mailbox = 0u; mailbox < CAN_MAILBOX_COUNT; ++mailbox) {
        if ((CAN->sTxMailBox[mailbox].TIR & CAN_TI0R_TXRQ) == 0u) {
            break;
        }
    }
    if (mailbox == CAN_MAILBOX_COUNT) {
        return RM_ERR_BUSY;
    }
    CAN->sTxMailBox[mailbox].TIR =
        ((id & CAN_STD_ID_MASK) << CAN_TI0R_STID_POS);
    CAN->sTxMailBox[mailbox].TDTR = (uint32_t)len;
    CAN->sTxMailBox[mailbox].TDLR =
        (uint32_t)frame[0] | ((uint32_t)frame[1] << 8) |
        ((uint32_t)frame[2] << 16) | ((uint32_t)frame[3] << 24);
    CAN->sTxMailBox[mailbox].TDHR =
        (uint32_t)frame[4] | ((uint32_t)frame[5] << 8) |
        ((uint32_t)frame[6] << 16) | ((uint32_t)frame[7] << 24);
    CAN->sTxMailBox[mailbox].TIR |= CAN_TI0R_TXRQ;
    /* Wait for this mailbox's request-complete flag so a delayed or failed
     * transmission is reported instead of being assumed successful on TXRQ.
     * On timeout the mailbox still owns the frame and will send it when the
     * bus permits; report success rather than letting the fragment queue
     * enqueue the same fragment again in a second mailbox. */
    {
        uint32_t done_bit = 1u << (8u * mailbox);
        uint32_t ok_bit = 1u << ((8u * mailbox) + 1u);
        uint32_t err_bit = 1u << ((8u * mailbox) + 3u);
        uint32_t guard = 200000u;
        uint32_t tsr;

        while (((CAN->TSR & done_bit) == 0u) && (--guard != 0u)) {
        }
        tsr = CAN->TSR;
        if ((tsr & done_bit) == 0u) {
            uint32_t abrq = CAN_TSR_ABRQ0 << (8u * mailbox);

            /* Try to abort the still-pending request.  If the abort
             * completes without TXOK, the frame never reached the bus and
             * the fragment queue may retry it.  If the mailbox is still
             * pending, it will transmit later; report success so the same
             * fragment is not put in a second mailbox. */
            CAN->TSR = abrq;
            guard = 100000u;
            while (((CAN->TSR & abrq) != 0u) && (--guard != 0u)) {
            }
            tsr = CAN->TSR;
            if ((tsr & ok_bit) != 0u) {
                CAN->TSR = done_bit;
                return RM_OK;
            }
            if ((tsr & done_bit) == 0u) {
                return RM_OK;
            }
            CAN->TSR = done_bit;
            return RM_ERR_BUSY;
        }
        if ((tsr & err_bit) != 0u) {
            CAN->TSR = done_bit; /* clear the completed request */
            return RM_ERR_IO;
        }
        if ((tsr & ok_bit) == 0u) {
            CAN->TSR = done_bit;
            return RM_ERR_IO;
        }
        CAN->TSR = done_bit;
    }
    return RM_OK;
}

static rm_err_t b_flash_read(void *ctx, uint32_t addr, void *dst, size_t len)
{
    (void)ctx;
    if (addr == FLASH_DEVICE_UID_ADDR) {
        memcpy(dst, (const void *)addr, (len > 12u) ? 12u : len);
        return RM_OK;
    }
    if ((addr < FI_BOARD_FLASH_BASE) ||
        ((addr + len) > (FI_BOARD_FLASH_BASE + FI_BOARD_FLASH_SPAN))) {
        return RM_ERR_PARAM;
    }
    memcpy(dst, (const void *)addr, len);
    return RM_OK;
}

static void flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u) {
        FLASH->KEYR = FLASH_UNLOCK_KEY1;
        FLASH->KEYR = FLASH_UNLOCK_KEY2;
    }
}

static void flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

static rm_err_t b_flash_write(void *ctx, uint32_t addr, const void *src,
                              size_t len)
{
    const uint16_t *p = (const uint16_t *)src;
    size_t words = (len + 1u) / 2u;
    size_t i;
    (void)ctx;

    flash_unlock();
    FLASH->CR |= FLASH_CR_PG;
    for (i = 0u; i < words; ++i) {
        *(volatile uint16_t *)(addr + (i * 2u)) = p[i];
        while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
        }
        if ((FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) != 0u) {
            /* Clear the sticky flags and stop before a later word could be
             * mistaken for a successful program. */
            FLASH->SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
            FLASH->CR &= ~FLASH_CR_PG;
            flash_lock();
            return RM_ERR_IO;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;
    flash_lock();
    return RM_OK;
}

static rm_err_t b_flash_erase(void *ctx, uint32_t addr)
{
    (void)ctx;
    flash_unlock();
    FLASH->CR |= FLASH_CR_PER;
    FLASH->AR = addr;
    FLASH->CR |= FLASH_CR_STRT;
    while ((FLASH->SR & FLASH_SR_BSY) != 0u) {
    }
    {
        bool failed = (FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) != 0u;

        FLASH->SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
        FLASH->CR &= ~FLASH_CR_PER;
        flash_lock();
        return failed ? RM_ERR_IO : RM_OK;
    }
}

static uint32_t b_irq_save(void *ctx)
{
    uint32_t state = __get_PRIMASK();
    (void)ctx;
    __disable_irq();
    return state;
}

static void b_irq_restore(void *ctx, uint32_t state)
{
    (void)ctx;
    __set_PRIMASK(state);
}

static void b_system_reset(void *ctx)
{
    (void)ctx;
    NVIC_SystemReset();
}

static void gpio_mode(GPIO_TypeDef *gpio, uint32_t pin, uint32_t mode)
{
    /* LL_GPIO_SetPinMode expects exactly one pin. */
    LL_GPIO_SetPinMode(gpio, pin, mode);
}

static bool board_clock_system(void)
{
    uint32_t guard = FI_SPI_GUARD;

    LL_RCC_HSI_Enable();
    while ((LL_RCC_HSI_IsReady() == 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    LL_FLASH_SetLatency(LL_FLASH_LATENCY_1);
#if defined(RCC_PLLSRC_PREDIV1_SUPPORT)
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSI, LL_RCC_PLL_MUL_12,
                                LL_RCC_PREDIV_DIV_2);
#else
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSI_DIV_2,
                                LL_RCC_PLL_MUL_12, LL_RCC_PREDIV_DIV_1);
#endif
    LL_RCC_PLL_Enable();
    guard = FI_SPI_GUARD;
    while ((LL_RCC_PLL_IsReady() == 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
    guard = FI_SPI_GUARD;
    while ((LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL) &&
           (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    SystemCoreClock = 48000000u;
    return true;
}

static void board_clock_gpio(void)
{
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_GPIOA |
                             LL_AHB1_GRP1_PERIPH_GPIOB);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_CAN);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_SPI1);

    /* PA5/6/7 = SPI1 SCK/MISO/MOSI, AF0 (one pin per LL call). */
    gpio_mode(GPIOA, LL_GPIO_PIN_5, LL_GPIO_MODE_ALTERNATE);
    gpio_mode(GPIOA, LL_GPIO_PIN_6, LL_GPIO_MODE_ALTERNATE);
    gpio_mode(GPIOA, LL_GPIO_PIN_7, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetAFPin_0_7(GPIOA, LL_GPIO_PIN_5, LL_GPIO_AF_0);
    LL_GPIO_SetAFPin_0_7(GPIOA, LL_GPIO_PIN_6, LL_GPIO_AF_0);
    LL_GPIO_SetAFPin_0_7(GPIOA, LL_GPIO_PIN_7, LL_GPIO_AF_0);
    LL_GPIO_SetPinSpeed(GPIOA, LL_GPIO_PIN_5, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinSpeed(GPIOA, LL_GPIO_PIN_6, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinSpeed(GPIOA, LL_GPIO_PIN_7, LL_GPIO_SPEED_FREQ_HIGH);
    /* PA4 CS, PA2 reset, PA0/PA1 spare outputs. */
    gpio_mode(GPIOA, LL_GPIO_PIN_4, LL_GPIO_MODE_OUTPUT);
    gpio_mode(GPIOA, LL_GPIO_PIN_2, LL_GPIO_MODE_OUTPUT);
    gpio_mode(GPIOA, LL_GPIO_PIN_0, LL_GPIO_MODE_OUTPUT);
    gpio_mode(GPIOA, LL_GPIO_PIN_1, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_4 | LL_GPIO_PIN_2);
    /* PA9 IRQ input pull-down. */
    gpio_mode(GPIOA, LL_GPIO_PIN_9, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(GPIOA, LL_GPIO_PIN_9, LL_GPIO_PULL_DOWN);
    /* RFID IRQ on PA9 -> EXTI9 (reference rising edge). */
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGCOMPEN;
    SYSCFG->EXTICR[2] =
        (SYSCFG->EXTICR[2] & ~(EXTI_CR_MASK << 4)) | 0u;
    EXTI->RTSR |= EXTI_RTSR_TR9;
    EXTI->IMR |= EXTI_IMR_IM9;
    NVIC_SetPriority(EXTI4_15_IRQn, 0u);
    NVIC_EnableIRQ(EXTI4_15_IRQn);
    /* PB3/4/5 RGB LED outputs. */
    gpio_mode(GPIOB, LL_GPIO_PIN_3, LL_GPIO_MODE_OUTPUT);
    gpio_mode(GPIOB, LL_GPIO_PIN_4, LL_GPIO_MODE_OUTPUT);
    gpio_mode(GPIOB, LL_GPIO_PIN_5, LL_GPIO_MODE_OUTPUT);
    /* PA11 = CAN1 RX, PA12 = CAN1 TX, AF4 (original board mapping). */
    gpio_mode(GPIOA, LL_GPIO_PIN_11, LL_GPIO_MODE_ALTERNATE);
    gpio_mode(GPIOA, LL_GPIO_PIN_12, LL_GPIO_MODE_ALTERNATE);
    LL_GPIO_SetAFPin_8_15(GPIOA, LL_GPIO_PIN_11, LL_GPIO_AF_4);
    LL_GPIO_SetAFPin_8_15(GPIOA, LL_GPIO_PIN_12, LL_GPIO_AF_4);
}

static void board_spi(void)
{
    LL_SPI_Disable(SPI1);
    LL_SPI_SetMode(SPI1, LL_SPI_MODE_MASTER);
    LL_SPI_SetDataWidth(SPI1, LL_SPI_DATAWIDTH_8BIT);
    LL_SPI_SetRxFIFOThreshold(SPI1, LL_SPI_RX_FIFO_TH_QUARTER);
    LL_SPI_SetClockPolarity(SPI1, LL_SPI_POLARITY_LOW);
    LL_SPI_SetClockPhase(SPI1, LL_SPI_PHASE_2EDGE);
    LL_SPI_SetBaudRatePrescaler(SPI1, LL_SPI_BAUDRATEPRESCALER_DIV32);
    LL_SPI_SetTransferBitOrder(SPI1, LL_SPI_MSB_FIRST);
    LL_SPI_SetNSSMode(SPI1, LL_SPI_NSS_SOFT);
    LL_SPI_Enable(SPI1);
}

static bool board_can(void)
{
    uint32_t guard = FI_SPI_GUARD;

    /* bxCAN exits reset in Sleep mode; clear SLEEP first. */
    CAN->MCR &= ~CAN_MCR_SLEEP;
    while (((CAN->MSR & CAN_MSR_SLAK) != 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    guard = FI_SPI_GUARD;
    CAN->MCR |= CAN_MCR_INRQ;
    while (((CAN->MSR & CAN_MSR_INAK) == 0u) && (--guard != 0u)) {
    }
    if (guard == 0u) {
        return false;
    }
    /* APB1 48 MHz, 1 Mbps, 62.5% sample: BRP=6, BS1=4, BS2=3, SJW=1. */
    CAN->BTR = (0u << 24) | (3u << 16) | (2u << 20) | (5u);

    /* Accept every standard ID into FIFO0. */
    CAN->FMR |= CAN_FMR_FINIT;
    CAN->FA1R &= ~CAN_FA1R_FACT0;
    CAN->sFilterRegister[0].FR1 = 0u;
    CAN->sFilterRegister[0].FR2 = 0u;
    CAN->FM1R &= ~CAN_FM1R_FBM0;      /* mask mode */
    CAN->FS1R |= CAN_FS1R_FSC0;       /* 32-bit */
    CAN->FFA1R &= ~CAN_FFA1R_FFA0;    /* FIFO0 */
    CAN->FA1R |= CAN_FA1R_FACT0;
    CAN->FMR &= ~CAN_FMR_FINIT;

    CAN->MCR &= ~CAN_MCR_INRQ;
    guard = FI_SPI_GUARD;
    while (((CAN->MSR & CAN_MSR_INAK) != 0u) && (--guard != 0u)) {
    }
    return (guard != 0u);
}

static void board_vector_relocate(void)
{
    const uint32_t *src = (const uint32_t *)VECTOR_TABLE_SRC_ADDR;
    uint32_t *dst = (uint32_t *)SRAM_BASE_ADDR;
    uint32_t i;

    for (i = 0u; i < VECTOR_COPY_SIZE_WORDS; ++i) {
        dst[i] = src[i];
    }
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGCOMPEN;
    SYSCFG->CFGR1 = 3u; /* MEM_MODE = SRAM at 0x00000000 */
    __DSB();
}

const fi_hal_t *fi_board_stm32f0_init(void)
{
    g_board_ok = board_clock_system();
    board_vector_relocate();
    board_clock_gpio();
    board_spi();
    g_board_ok = g_board_ok && board_can();
    (void)SysTick_Config(SystemCoreClock / 1000u);

    memset(&g_hal, 0, sizeof(g_hal));
    g_hal.ctx = NULL;
    g_hal.spi_transfer = b_spi;
    g_hal.spi_cs_assert = b_cs_assert;
    g_hal.spi_cs_release = b_cs_release;
    g_hal.rfid_reset = b_reset;
    g_hal.delay_ms = b_delay;
    g_hal.now_ms = b_now;
    g_hal.gpio_write = b_gpio;
    g_hal.can_send = b_can_send;
    g_hal.flash_read = b_flash_read;
    g_hal.flash_write = b_flash_write;
    g_hal.flash_erase_page = b_flash_erase;
    g_hal.irq_save = b_irq_save;
    g_hal.irq_restore = b_irq_restore;
    g_hal.system_reset = b_system_reset;
    return &g_hal;
}

bool fi_board_stm32f0_ready(void)
{
    return g_board_ok;
}

rm_err_t fi_board_stm32f0_last_rx_error(void)
{
    return g_last_rx_error;
}

void fi_board_stm32f0_bind_app(fi_app_t *app)
{
    g_app = app;
}

void fi_board_stm32f0_poll(fi_app_t *app)
{
    while ((CAN->RF0R & CAN_RF0R_FMP0) != 0u) {
        uint32_t id = (CAN->sFIFOMailBox[0].RIR >> CAN_TI0R_STID_POS) &
                      CAN_STD_ID_MASK;
        uint8_t dlc = (uint8_t)(CAN->sFIFOMailBox[0].RDTR & CAN_DLC_MASK);
        uint8_t data[8];
        uint32_t low;
        uint32_t high;

        if (dlc > 8u) {
            dlc = 8u;
        }
        low = CAN->sFIFOMailBox[0].RDLR;
        high = CAN->sFIFOMailBox[0].RDHR;
        data[0] = (uint8_t)low;
        data[1] = (uint8_t)(low >> 8);
        data[2] = (uint8_t)(low >> 16);
        data[3] = (uint8_t)(low >> 24);
        data[4] = (uint8_t)high;
        data[5] = (uint8_t)(high >> 8);
        data[6] = (uint8_t)(high >> 16);
        data[7] = (uint8_t)(high >> 24);
        CAN->RF0R |= CAN_RF0R_RFOM0;
        if (app != NULL) {
            rm_err_t rc = fi_app_handle_can(app, id, data, dlc);

            if (rc != RM_OK) {
                g_last_rx_error = rc;
            }
        }
    }
}
