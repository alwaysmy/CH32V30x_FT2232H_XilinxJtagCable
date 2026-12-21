#include "dap_phy.h"
#include "board_cfg.h"
#include "usb_config.h"
#include "ch32v30x.h"

#ifdef CONFIG_USB_HS
#define SWD_USB_IRQn USBHS_IRQn
#else
#define SWD_USB_IRQn OTG_FS_IRQn
#endif

/* ============================================================================
 * CH32V30x SWD Wire PHY Backend (PB13=SWCLK, PB14=SWDIO/MISO, PB15=MOSI, PB12=nRST)
 * Supports SWD_SPI_DUAL_WIRE=0 (single-wire PB14) and SWD_SPI_DUAL_WIRE=1 (PB15+PB14)
 * ============================================================================ */

static uint32_t s_delay_loops = 12U; /* ~1 MHz default at 144 MHz */
static uint32_t s_clock_hz    = 1000000U;
static uint8_t  s_turnaround  = 1U;
static uint8_t  s_data_phase  = 0U;
static uint8_t  s_idle_cycles = 0U;
static uint8_t  s_connected   = 0U;
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
static uint8_t  s_use_spi        = 1U;
static uint8_t  s_spi_fast_burst = 0U;
static uint16_t s_spi_br         = SPI_BaudRatePrescaler_256; /* 562.5 kHz <= 1 MHz default */
#endif

#if defined(__GNUC__)
#define SWD_ALWAYS_INLINE static inline __attribute__((always_inline))
#define SWD_HOT_O2        __attribute__((optimize("O2")))
#else
#define SWD_ALWAYS_INLINE static inline
#define SWD_HOT_O2
#endif

SWD_ALWAYS_INLINE uint32_t pin_to_bit(uint16_t gpio_pin)
{
    return (uint32_t)__builtin_ctz((unsigned int)gpio_pin);
}

SWD_ALWAYS_INLINE void swd_gpio_cfg(GPIO_TypeDef *port, uint16_t pin, uint32_t mode_cnf)
{
    uint32_t pos = pin_to_bit(pin);
    if (pos < 8U) {
        uint32_t shift = pos * 4U;
        port->CFGLR = (port->CFGLR & ~(0xFU << shift)) | (mode_cnf << shift);
    } else {
        uint32_t shift = (pos - 8U) * 4U;
        port->CFGHR = (port->CFGHR & ~(0xFU << shift)) | (mode_cnf << shift);
    }
}

/* CH32V30x GPIO CNF/MODE nibbles:
 * 0x3 = Out_PP 50MHz, 0x7 = Out_OD 50MHz, 0x8 = Input Pull-Up/Down, 0x4 = Input Floating */
SWD_ALWAYS_INLINE void swclk_out_pp(void) { swd_gpio_cfg(SWD_CLK_PORT, SWD_CLK_PIN, 0x3U); }
SWD_ALWAYS_INLINE void swclk_in_pu(void)  { SWD_CLK_PORT->BSHR = SWD_CLK_PIN; swd_gpio_cfg(SWD_CLK_PORT, SWD_CLK_PIN, 0x8U); }
SWD_ALWAYS_INLINE void swdio_out_pp(void) { swd_gpio_cfg(SWD_DIO_PORT, SWD_DIO_PIN, 0x3U); }
SWD_ALWAYS_INLINE void swdio_in_pu(void)
{
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    /* Dual-wire: float MOSI (PB15) Hi-Z so target drives SWDIO/MISO (PB14) with zero contention */
    swd_gpio_cfg(SWD_DIO_PORT, SWD_DIO_PIN, 0x4U);
#else
    SWD_DIO_PORT->BSHR = SWD_DIO_PIN;
    swd_gpio_cfg(SWD_DIO_PORT, SWD_DIO_PIN, 0x8U);
#endif
}
SWD_ALWAYS_INLINE void nrst_out_od(void)  { swd_gpio_cfg(SWD_NRST_PORT, SWD_NRST_PIN, 0x7U); }

SWD_ALWAYS_INLINE void swclk_set(void)    { SWD_CLK_PORT->BSHR = SWD_CLK_PIN; }
SWD_ALWAYS_INLINE void swclk_clr(void)    { SWD_CLK_PORT->BCR  = SWD_CLK_PIN; }
SWD_ALWAYS_INLINE void swdio_set(void)    { SWD_DIO_PORT->BSHR = SWD_DIO_PIN; }
SWD_ALWAYS_INLINE void swdio_clr(void)    { SWD_DIO_PORT->BCR  = SWD_DIO_PIN; }
SWD_ALWAYS_INLINE void nrst_set(void)     { SWD_NRST_PORT->BSHR = SWD_NRST_PIN; }
SWD_ALWAYS_INLINE void nrst_clr(void)     { SWD_NRST_PORT->BCR  = SWD_NRST_PIN; }

SWD_ALWAYS_INLINE uint32_t swdio_read(void)
{
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    return (SWD_DIO_IN_PORT->INDR & SWD_DIO_IN_PIN) ? 1U : 0U;
#else
    return (SWD_DIO_PORT->INDR & SWD_DIO_PIN) ? 1U : 0U;
#endif
}

SWD_ALWAYS_INLINE uint32_t swclk_read(void)
{
    return (SWD_CLK_PORT->INDR & SWD_CLK_PIN) ? 1U : 0U;
}

SWD_ALWAYS_INLINE uint32_t nrst_read(void)
{
    return (SWD_NRST_PORT->INDR & SWD_NRST_PIN) ? 1U : 0U;
}

SWD_ALWAYS_INLINE void swd_half_delay(void)
{
    uint32_t n = s_delay_loops;
    while (n--) {
        __asm volatile ("nop");
    }
}

SWD_ALWAYS_INLINE void swd_write_bit_fast(uint32_t bit)
{
    if (SWD_CLK_PORT == SWD_DIO_PORT) {
        uint32_t bshr = ((uint32_t)SWD_CLK_PIN << 16)
                      | ((bit & 1U) ? (uint32_t)SWD_DIO_PIN : ((uint32_t)SWD_DIO_PIN << 16));
        SWD_CLK_PORT->BSHR = bshr;
    } else {
        if (bit & 1U) SWD_DIO_PORT->BSHR = SWD_DIO_PIN; else SWD_DIO_PORT->BCR = SWD_DIO_PIN;
        SWD_CLK_PORT->BCR = SWD_CLK_PIN;
    }
    __asm volatile ("nop");
    SWD_CLK_PORT->BSHR = SWD_CLK_PIN;
}

SWD_ALWAYS_INLINE uint32_t swd_read_bit_fast(void)
{
    SWD_CLK_PORT->BCR  = SWD_CLK_PIN;
    __asm volatile ("nop");
    uint32_t val = swdio_read();
    SWD_CLK_PORT->BSHR = SWD_CLK_PIN;
    return val;
}

SWD_ALWAYS_INLINE void swd_write_bit(uint32_t bit)
{
    if (bit & 1U) swdio_set(); else swdio_clr();
    swclk_clr();
    if (s_delay_loops) swd_half_delay();
    swclk_set();
    if (s_delay_loops) swd_half_delay();
}

SWD_ALWAYS_INLINE uint32_t swd_read_bit(void)
{
    uint32_t val;
    swclk_clr();
    if (s_delay_loops) swd_half_delay();
    val = swdio_read();
    swclk_set();
    if (s_delay_loops) swd_half_delay();
    return val;
}

SWD_ALWAYS_INLINE void swd_clock_cycle_fast(void)
{
    SWD_CLK_PORT->BCR = SWD_CLK_PIN;
    __asm volatile ("nop");
    SWD_CLK_PORT->BSHR = SWD_CLK_PIN;
}

SWD_ALWAYS_INLINE void swd_clock_cycle(void)
{
    swclk_clr();
    if (s_delay_loops) swd_half_delay();
    swclk_set();
    if (s_delay_loops) swd_half_delay();
}

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
/* Atomic GPIOB->CFGHR switch for PB13 (SCK), PB14 (MISO), PB15 (MOSI) */
#define SWD_SPI_CFGHR_MASK      0x000FFFFFU
#define SWD_SPI_CFGHR_SPI_TX    0xB8B00000U /* PB15=AF_PP, PB14=IPU, PB13=AF_PP */
#define SWD_SPI_CFGHR_SPI_RX    0x48B00000U /* PB15=IN_FLT, PB14=IPU, PB13=AF_PP */
#define SWD_SPI_CFGHR_GPIO_TX   0x38300000U /* PB15=OUT_PP, PB14=IPU, PB13=OUT_PP */
#define SWD_SPI_CFGHR_GPIO_RX   0x48300000U /* PB15=IN_FLT, PB14=IPU, PB13=OUT_PP */

SWD_ALWAYS_INLINE void swd_pins_spi_tx(void)
{
    GPIOB->CFGHR = (GPIOB->CFGHR & SWD_SPI_CFGHR_MASK) | SWD_SPI_CFGHR_SPI_TX;
}

SWD_ALWAYS_INLINE void swd_pins_spi_rx(void)
{
    GPIOB->CFGHR = (GPIOB->CFGHR & SWD_SPI_CFGHR_MASK) | SWD_SPI_CFGHR_SPI_RX;
}

SWD_ALWAYS_INLINE void swd_pins_gpio_tx(void)
{
    GPIOB->CFGHR = (GPIOB->CFGHR & SWD_SPI_CFGHR_MASK) | SWD_SPI_CFGHR_GPIO_TX;
}

SWD_ALWAYS_INLINE void swd_pins_gpio_rx(void)
{
    GPIOB->CFGHR = (GPIOB->CFGHR & SWD_SPI_CFGHR_MASK) | SWD_SPI_CFGHR_GPIO_RX;
}

static void swd_spi_drain_rx(void)
{
    volatile uint16_t dummy;
    if (SWD_SPI_PERIPH->STATR & (SPI_I2S_FLAG_RXNE | SPI_I2S_FLAG_OVR)) {
        dummy = SWD_SPI_PERIPH->DATAR;
        dummy = SWD_SPI_PERIPH->STATR;
        (void)dummy;
    }
}

static void swd_spi_apply_config(void)
{
    if (SWD_SPI_PERIPH->CTLR1 & SPI_CTLR1_SPE) {
        uint32_t to = 10000U;
        while ((SWD_SPI_PERIPH->STATR & SPI_I2S_FLAG_BSY) && --to) {}
    }
    SWD_SPI_PERIPH->CTLR1 = 0U;
    SWD_SPI_PERIPH->CTLR2 = 0U;
    /* CH32V307 SPI2/SPI3 RXNE may default to 1 after reset; flush RXNE/OVR */
    swd_spi_drain_rx();
    SWD_SPI_PERIPH->CTLR1 = SPI_Mode_Master
                          | SPI_Direction_2Lines_FullDuplex
                          | SPI_DataSize_8b
                          | SPI_CPOL_High
                          | SPI_CPHA_2Edge
                          | SPI_NSS_Soft
                          | SPI_FirstBit_LSB
                          | s_spi_br;
    SWD_SPI_PERIPH->CTLR1 |= SPI_CTLR1_SPE;
    swd_spi_drain_rx();
}

SWD_ALWAYS_INLINE uint8_t swd_spi_xfer_u8(uint8_t b)
{
    uint32_t to = 20000U;
    while (((SWD_SPI_PERIPH->STATR & SPI_I2S_FLAG_TXE) == 0U) && --to) {}
    SWD_SPI_PERIPH->DATAR = b;
    to = 20000U;
    while (((SWD_SPI_PERIPH->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    return (uint8_t)SWD_SPI_PERIPH->DATAR;
}

SWD_ALWAYS_INLINE void swd_spi_wait_bsy(void)
{
    uint32_t to = 20000U;
    while ((SWD_SPI_PERIPH->STATR & SPI_I2S_FLAG_BSY) && --to) {}
}

SWD_ALWAYS_INLINE void swd_spi_tx_u8(uint8_t b)
{
    (void)swd_spi_xfer_u8(b);
    swd_spi_wait_bsy();
}

SWD_ALWAYS_INLINE void swd_spi_tx_u8_fast(uint8_t b)
{
    SPI_TypeDef *spi = SWD_SPI_PERIPH;
    uint32_t to = 2000U;
    spi->DATAR = b;
    while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    (void)spi->DATAR;
    to = 2000U;
    while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
}

SWD_ALWAYS_INLINE uint32_t swd_spi_rx_u32(void)
{
    /* Strict 1-byte-in-flight transfer: immune to RX OVR under USB HS ISR preemption
     * with zero IRQ masking. */
    uint32_t r0 = swd_spi_xfer_u8(0xFFU);
    uint32_t r1 = swd_spi_xfer_u8(0xFFU);
    uint32_t r2 = swd_spi_xfer_u8(0xFFU);
    uint32_t r3 = swd_spi_xfer_u8(0xFFU);
    swd_spi_wait_bsy();
    return r0 | (r1 << 8) | (r2 << 16) | (r3 << 24);
}

SWD_ALWAYS_INLINE void swd_spi_tx_u32(uint32_t val)
{
    (void)swd_spi_xfer_u8((uint8_t)(val & 0xFFU));
    (void)swd_spi_xfer_u8((uint8_t)((val >> 8) & 0xFFU));
    (void)swd_spi_xfer_u8((uint8_t)((val >> 16) & 0xFFU));
    (void)swd_spi_xfer_u8((uint8_t)((val >> 24) & 0xFFU));
    swd_spi_wait_bsy();
}

#if defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
SWD_ALWAYS_INLINE uint32_t swd_parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    return (0x6996U >> (v & 0xFU)) & 1U;
}

SWD_ALWAYS_INLINE void swd_usbhs_irq_mask(void)
{
    PFIC->IRER[(uint32_t)SWD_USB_IRQn >> 5] = (1U << ((uint32_t)SWD_USB_IRQn & 0x1FU));
    __asm volatile ("" ::: "memory");
}

SWD_ALWAYS_INLINE void swd_usbhs_irq_unmask(void)
{
    __asm volatile ("" ::: "memory");
    PFIC->IENR[(uint32_t)SWD_USB_IRQn >> 5] = (1U << ((uint32_t)SWD_USB_IRQn & 0x1FU));
}

/* Gapless 2-byte-pipelined 32-bit SPI2 burst (used only at PCLK1/4 = 36 MHz where the
 * entire 4-byte burst takes 0.89 us; masks active USB IRQ without fence.i for 0% RX OVR).
 * Always wait for BSY==0 before switching GPIOB->CFGHR away from AF_PP so the final
 * SCK edge finishes cleanly on CH32V30x SPI2. */
SWD_ALWAYS_INLINE uint32_t swd_spi_rx_u32_fast(void)
{
    SPI_TypeDef *spi = SWD_SPI_PERIPH;
    uint32_t to;
    swd_usbhs_irq_mask();
    spi->DATAR = 0xFFU;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_TXE) == 0U) && --to) {}
    spi->DATAR = 0xFFU;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    uint32_t r0 = (uint8_t)spi->DATAR;
    spi->DATAR = 0xFFU;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    uint32_t r1 = (uint8_t)spi->DATAR;
    spi->DATAR = 0xFFU;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    uint32_t r2 = (uint8_t)spi->DATAR;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    uint32_t r3 = (uint8_t)spi->DATAR;
    to = 2000U; while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
    swd_usbhs_irq_unmask();
    return r0 | (r1 << 8) | (r2 << 16) | (r3 << 24);
}

SWD_ALWAYS_INLINE void swd_spi_tx_u32_fast(uint32_t val)
{
    SPI_TypeDef *spi = SWD_SPI_PERIPH;
    uint32_t to;
    swd_usbhs_irq_mask();
    spi->DATAR = (uint8_t)(val & 0xFFU);
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_TXE) == 0U) && --to) {}
    spi->DATAR = (uint8_t)((val >> 8) & 0xFFU);
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    (void)spi->DATAR;
    spi->DATAR = (uint8_t)((val >> 16) & 0xFFU);
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    (void)spi->DATAR;
    spi->DATAR = (uint8_t)((val >> 24) & 0xFFU);
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    (void)spi->DATAR;
    to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
    (void)spi->DATAR;
    to = 2000U; while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
    swd_usbhs_irq_unmask();
}
#endif
#endif

void dap_phy_delay_us(uint32_t us)
{
    /* ~144 MHz core clock: ~36 loop iterations per microsecond */
    uint32_t cycles_per_us = (SystemCoreClock / 4000000U);
    if (cycles_per_us == 0U) cycles_per_us = 1U;
    while (us--) {
        volatile uint32_t n = cycles_per_us;
        while (n--) {
            __asm volatile ("nop");
        }
    }
}

void dap_phy_init(void)
{
    RCC_APB2PeriphClockCmd(SWD_GPIO_RCC, ENABLE);
    swclk_set();
    swdio_set();
    nrst_set();
    swclk_out_pp();
    swdio_out_pp();
    nrst_out_od();
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    SWD_DIO_IN_PORT->BSHR = SWD_DIO_IN_PIN;
    swd_gpio_cfg(SWD_DIO_IN_PORT, SWD_DIO_IN_PIN, 0x8U);
    RCC_APB1PeriphClockCmd(SWD_SPI_RCC, ENABLE);
    dap_phy_set_clock(s_clock_hz);
    if (s_use_spi) {
        swd_spi_apply_config();
    }
#endif
    s_connected = 1U;
}

void dap_phy_deinit(void)
{
    if (!s_connected) return;
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    SWD_SPI_PERIPH->CTLR1 &= ~SPI_CTLR1_SPE;
#endif
    swclk_in_pu();
    swdio_in_pu();
    nrst_set();
    s_connected = 0U;
}

void dap_phy_set_clock(uint32_t clock_hz)
{
    if (clock_hz == 0U) clock_hz = 1000000U;
    s_clock_hz = clock_hz;

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    /* Query actual APB1 clock (PCLK1 = 144 MHz default on CH32V30x).
     * Pick fastest SPI2 prescaler <= clock_hz; fall back to bit-bang below PCLK1/256. */
    RCC_ClocksTypeDef clks;
    RCC_GetClocksFreq(&clks);
    uint32_t pclk = (clks.PCLK1_Frequency > 0U) ? clks.PCLK1_Frequency : SystemCoreClock;
    if (clock_hz >= (pclk / 4U)) {
        s_spi_br = SPI_BaudRatePrescaler_4;
        s_use_spi = 1U;
        s_spi_fast_burst = 1U;
    } else if (clock_hz >= (pclk / 8U)) {
        s_spi_br = SPI_BaudRatePrescaler_8;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else if (clock_hz >= (pclk / 16U)) {
        s_spi_br = SPI_BaudRatePrescaler_16;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else if (clock_hz >= (pclk / 32U)) {
        s_spi_br = SPI_BaudRatePrescaler_32;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else if (clock_hz >= (pclk / 64U)) {
        s_spi_br = SPI_BaudRatePrescaler_64;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else if (clock_hz >= (pclk / 128U)) {
        s_spi_br = SPI_BaudRatePrescaler_128;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else if (clock_hz >= (pclk / 256U)) {
        s_spi_br = SPI_BaudRatePrescaler_256;
        s_use_spi = 1U;
        s_spi_fast_burst = 0U;
    } else {
        s_use_spi = 0U;
        s_spi_fast_burst = 0U;
    }
    if (s_connected && s_use_spi) {
        swd_spi_apply_config();
    }
#endif

    /* Keep GPIO ACK/TA/bit-bang SWCLK <= requested clock_hz across all speed tiers.
     * Base GPIO half-period overhead is ~6 cycles; each delay loop adds ~4 cycles. */
    uint32_t half_cycles = (SystemCoreClock / 2U) / clock_hz;
    s_delay_loops = (half_cycles > 6U) ? (((half_cycles - 6U) / 4U) + 1U) : 0U;
}

void dap_phy_swd_configure(uint8_t turnaround, uint8_t data_phase)
{
    s_turnaround = (turnaround >= 1U && turnaround <= 4U) ? turnaround : 1U;
    s_data_phase = data_phase ? 1U : 0U;
}

void dap_phy_set_idle_cycles(uint8_t idle_cycles)
{
    s_idle_cycles = idle_cycles;
}

uint8_t dap_phy_swj_pins(uint8_t pin_out, uint8_t pin_sel, uint32_t wait_us)
{
    if (!s_connected) {
        RCC_APB2PeriphClockCmd(SWD_GPIO_RCC, ENABLE);
    }

    if (pin_sel & DAP_SWJ_SWCLK_TCK) {
        swclk_out_pp();
        if (pin_out & DAP_SWJ_SWCLK_TCK) swclk_set(); else swclk_clr();
    }
    if (pin_sel & DAP_SWJ_SWDIO_TMS) {
        swdio_out_pp();
        if (pin_out & DAP_SWJ_SWDIO_TMS) swdio_set(); else swdio_clr();
    }
    if (pin_sel & DAP_SWJ_nRESET) {
        nrst_out_od();
        if (pin_out & DAP_SWJ_nRESET) nrst_set(); else nrst_clr();
    }

    if (wait_us > 0U) {
        if (wait_us > 3000000U) wait_us = 3000000U;
        uint32_t elapsed = 0U;
        while (elapsed < wait_us) {
            uint8_t cur = 0U;
            if (swclk_read()) cur |= DAP_SWJ_SWCLK_TCK;
            if (swdio_read()) cur |= DAP_SWJ_SWDIO_TMS;
            if (nrst_read())  cur |= DAP_SWJ_nRESET;
            if (((cur ^ pin_out) & pin_sel & (DAP_SWJ_SWCLK_TCK | DAP_SWJ_SWDIO_TMS | DAP_SWJ_nRESET)) == 0U) {
                break;
            }
            dap_phy_delay_us(10U);
            elapsed += 10U;
        }
    }

    uint8_t status = 0U;
    if (swclk_read()) status |= DAP_SWJ_SWCLK_TCK;
    if (swdio_read()) status |= DAP_SWJ_SWDIO_TMS;
    if (nrst_read())  status |= DAP_SWJ_nRESET;
    return status;
}

void dap_phy_swj_sequence(uint32_t bit_count, const uint8_t *data)
{
#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    if (s_connected && s_use_spi && bit_count >= 8U) {
        if ((SWD_CLK_PORT->OUTDR & SWD_CLK_PIN) == 0U) {
            swdio_clr();
            swclk_set();
        }
        swd_pins_spi_tx();
        while (bit_count >= 8U) {
#if defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
            if (s_spi_fast_burst) {
                swd_spi_tx_u8_fast(*data++);
            } else {
                swd_spi_tx_u8(*data++);
            }
#else
            swd_spi_tx_u8(*data++);
#endif
            bit_count -= 8U;
        }
        swdio_set();
        swd_pins_gpio_tx();
        if (bit_count == 0U) {
            return;
        }
    }
#endif
    uint32_t n = 0U;
    uint8_t  val = 0U;
    swdio_out_pp();
    while (bit_count--) {
        if (n == 0U) {
            val = *data++;
            n = 8U;
        }
        swd_write_bit(val & 1U);
        val >>= 1;
        n--;
    }
}

void dap_phy_swd_sequence_out(uint32_t bit_count, const uint8_t *data)
{
    dap_phy_swj_sequence(bit_count, data);
}

void dap_phy_swd_sequence_in(uint32_t bit_count, uint8_t *data)
{
    uint32_t n = 0U;
    uint8_t  val = 0U;
    swdio_in_pu();
    while (bit_count--) {
        uint32_t bit = swd_read_bit();
        val |= (uint8_t)(bit << n);
        n++;
        if (n == 8U) {
            *data++ = val;
            val = 0U;
            n = 0U;
        }
    }
    if (n > 0U) {
        *data = val;
    }
}

SWD_HOT_O2 uint8_t dap_phy_swd_transfer(uint8_t request, uint32_t *data)
{
    uint32_t ack = 0U;
    uint32_t bit, val, parity;
    uint32_t n;
    const uint32_t fast = (s_delay_loops == 0U);

    parity = ((request >> 0) + (request >> 1) + (request >> 2) + (request >> 3)) & 1U;

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1)
    if (s_connected && s_use_spi) {
        /* Ensure PB13 ODR=1 (SPI Mode 3 idle HIGH) before switching to AF_PP so a prior
         * dap_phy_swj_pins(SWCLK=0) cannot emit a spurious rising edge with SWDIO=1. */
        if ((SWD_CLK_PORT->OUTDR & SWD_CLK_PIN) == 0U) {
            swdio_clr();
            swclk_set();
        }

        /* 1. Packet Request (8 bits LSB-first) via hardware SPI2 */
        uint8_t req_byte = (uint8_t)(0x81U | ((request & 0x0FU) << 1) | (parity << 5));
        swd_pins_spi_tx();
#if defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
        if (s_spi_fast_burst) {
            swd_spi_tx_u8_fast(req_byte);
        } else {
            swd_spi_tx_u8(req_byte);
        }
#else
        swd_spi_tx_u8(req_byte);
#endif

        /* 2. Turnaround (Host -> Target) + 3-bit ACK via GPIO (MOSI Hi-Z) */
        swd_pins_gpio_rx();
        if (fast) {
            for (n = s_turnaround; n > 0U; n--) swd_clock_cycle_fast();
            ack  = (swd_read_bit_fast() << 0);
            ack |= (swd_read_bit_fast() << 1);
            ack |= (swd_read_bit_fast() << 2);
        } else {
            for (n = s_turnaround; n > 0U; n--) swd_clock_cycle();
            ack  = (swd_read_bit() << 0);
            ack |= (swd_read_bit() << 1);
            ack |= (swd_read_bit() << 2);
        }

        if (ack == SWD_ACK_OK) {
            if (request & DAP_TRANSFER_RnW) {
                /* 3A. Read 32-bit data via SPI2 */
                swd_pins_spi_rx();
#if defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
                val = s_spi_fast_burst ? swd_spi_rx_u32_fast() : swd_spi_rx_u32();
#else
                val = swd_spi_rx_u32();
#endif
                swd_pins_gpio_rx();

                bit = fast ? swd_read_bit_fast() : swd_read_bit(); /* Parity */
                for (n = s_turnaround; n > 0U; n--) {
                    if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                }
                swdio_set();
                swd_pins_gpio_tx();

                if ((((uint32_t)__builtin_parity(val)) ^ bit) & 1U) {
                    ack = 0x08U; /* Parity error */
                } else if (data) {
                    *data = val;
                }
            } else {
                /* 3B. Turnaround + Write 32-bit data via SPI2 */
                for (n = s_turnaround; n > 0U; n--) {
                    if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                }
                val = data ? *data : 0U;
                swd_pins_spi_tx();
#if defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
                if (s_spi_fast_burst) {
                    swd_spi_tx_u32_fast(val);
                } else {
                    swd_spi_tx_u32(val);
                }
#else
                swd_spi_tx_u32(val);
#endif
                swdio_set();
                swd_pins_gpio_tx();

                bit = (uint32_t)__builtin_parity(val);
                if (fast) swd_write_bit_fast(bit); else swd_write_bit(bit);
            }

            /* 4. Idle cycles (enforce >= 2 low cycles after SWD writes so strict
             *    SW-DPs such as AGM AG32VF303 settle before the next Start bit;
             *    reads keep s_idle_cycles untouched for full throughput). */
            {
                uint32_t idle = (!(request & DAP_TRANSFER_RnW) && (s_idle_cycles < 2U))
                                    ? 2U : s_idle_cycles;
                if (idle > 0U) {
                    swdio_clr();
                    for (n = idle; n > 0U; n--) {
                        if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                    }
                }
            }
            swdio_set();
            return (uint8_t)ack;
        }

        /* WAIT / FAULT / NO_ACK: already in GPIO_RX, handle cleanly */
        if (ack == SWD_ACK_WAIT || ack == SWD_ACK_FAULT) {
            if (s_data_phase && (request & DAP_TRANSFER_RnW)) {
                for (n = 33U; n > 0U; n--) {
                    if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                }
            }
            for (n = s_turnaround; n > 0U; n--) {
                if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
            }
            swdio_set();
            swd_pins_gpio_tx();
            if (s_data_phase && !(request & DAP_TRANSFER_RnW)) {
                swdio_clr();
                for (n = 33U; n > 0U; n--) {
                    if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                }
            }
            swdio_set();
            return (uint8_t)ack;
        }

        for (n = s_turnaround + 33U; n > 0U; n--) {
            if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
        }
        swdio_set();
        swd_pins_gpio_tx();
        return (uint8_t)ack;
    }
#endif

    /* 1. Packet Request (8 bits): Start(1), APnDP, RnW, A2, A3, Parity, Stop(0), Park(1) */
    swdio_out_pp();
    if (fast) {
        swd_write_bit_fast(1U);              /* Start */
        swd_write_bit_fast(request >> 0);    /* APnDP */
        swd_write_bit_fast(request >> 1);    /* RnW */
        swd_write_bit_fast(request >> 2);    /* A2 */
        swd_write_bit_fast(request >> 3);    /* A3 */
        swd_write_bit_fast(parity);          /* Parity */
        swd_write_bit_fast(0U);              /* Stop */
        swd_write_bit_fast(1U);              /* Park */
    } else {
        swd_write_bit(1U);
        swd_write_bit(request >> 0);
        swd_write_bit(request >> 1);
        swd_write_bit(request >> 2);
        swd_write_bit(request >> 3);
        swd_write_bit(parity);
        swd_write_bit(0U);
        swd_write_bit(1U);
    }

    /* 2. Turnaround (Host -> Target) */
    swdio_in_pu();
    for (n = s_turnaround; n > 0U; n--) {
        swd_clock_cycle();
    }

    /* 3. Acknowledge (3 bits LSB first) */
    if (fast) {
        ack  = (swd_read_bit_fast() << 0);
        ack |= (swd_read_bit_fast() << 1);
        ack |= (swd_read_bit_fast() << 2);
    } else {
        ack  = (swd_read_bit() << 0);
        ack |= (swd_read_bit() << 1);
        ack |= (swd_read_bit() << 2);
    }

    if (ack == SWD_ACK_OK) {
        if (request & DAP_TRANSFER_RnW) {
            /* Read 32-bit data + parity */
            val = 0U;
            parity = 0U;
            if (fast) {
                for (n = 0U; n < 32U; n++) {
                    bit = swd_read_bit_fast();
                    parity += bit;
                    val |= (bit << n);
                }
                bit = swd_read_bit_fast(); /* Parity bit */
            } else {
                for (n = 0U; n < 32U; n++) {
                    bit = swd_read_bit();
                    parity += bit;
                    val |= (bit << n);
                }
                bit = swd_read_bit(); /* Parity bit */
            }

            /* Turnaround (Target -> Host) */
            for (n = s_turnaround; n > 0U; n--) {
                swd_clock_cycle();
            }
            swdio_out_pp();

            if ((parity ^ bit) & 1U) {
                ack = 0x08U; /* DAP_TRANSFER_MISMATCH / Parity error */
            }
            if (data) *data = val;
        } else {
            /* Turnaround (Target -> Host) */
            for (n = s_turnaround; n > 0U; n--) {
                swd_clock_cycle();
            }
            swdio_out_pp();

            /* Write 32-bit data + parity */
            val = data ? *data : 0U;
            parity = 0U;
            if (fast) {
                for (n = 0U; n < 32U; n++) {
                    bit = val & 1U;
                    swd_write_bit_fast(bit);
                    parity += bit;
                    val >>= 1;
                }
                swd_write_bit_fast(parity & 1U);
            } else {
                for (n = 0U; n < 32U; n++) {
                    bit = val & 1U;
                    swd_write_bit(bit);
                    parity += bit;
                    val >>= 1;
                }
                swd_write_bit(parity & 1U);
            }
        }

        /* Idle cycles (enforce >= 2 low cycles after SWD writes) */
        {
            uint32_t idle = (!(request & DAP_TRANSFER_RnW) && (s_idle_cycles < 2U))
                                ? 2U : s_idle_cycles;
            if (idle > 0U) {
                swdio_clr();
                for (n = idle; n > 0U; n--) {
                    if (fast) swd_clock_cycle_fast(); else swd_clock_cycle();
                }
            }
        }
        swdio_set();
        return (uint8_t)ack;
    }

    /* WAIT or FAULT response */
    if (ack == SWD_ACK_WAIT || ack == SWD_ACK_FAULT) {
        if (s_data_phase && (request & DAP_TRANSFER_RnW)) {
            for (n = 33U; n > 0U; n--) swd_clock_cycle();
        }
        for (n = s_turnaround; n > 0U; n--) swd_clock_cycle();
        swdio_out_pp();
        if (s_data_phase && !(request & DAP_TRANSFER_RnW)) {
            swdio_clr();
            for (n = 33U; n > 0U; n--) swd_clock_cycle();
        }
        swdio_set();
        return (uint8_t)ack;
    }

    /* Protocol error (NO_ACK): clock out 33 cycles + turnaround and reclaim bus */
    for (n = s_turnaround + 33U; n > 0U; n--) {
        swd_clock_cycle();
    }
    swdio_out_pp();
    swdio_set();
    return (uint8_t)ack;
}

static uint8_t swd_xfer_retry_fallback(uint8_t req, uint32_t *data, uint16_t retry_limit,
                                       volatile uint8_t *abort_flag)
{
    uint32_t retry = retry_limit;
    uint8_t ack;
    do {
        ack = dap_phy_swd_transfer(req, data);
    } while ((ack == SWD_ACK_WAIT) && retry-- && !(*abort_flag));
    return ack;
}

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1) && defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
SWD_ALWAYS_INLINE uint8_t swd_make_req_byte(uint8_t request)
{
    uint32_t p = ((request >> 0) + (request >> 1) + (request >> 2) + (request >> 3)) & 1U;
    return (uint8_t)(0x81U | ((request & 0x0FU) << 1) | (p << 5));
}

__attribute__((noinline))
static void swd_spi_fast_error_cleanup(uint32_t ack, uint8_t is_write, uint32_t cfghr_gpio_tx)
{
    if (ack == SWD_ACK_WAIT || ack == SWD_ACK_FAULT) {
        if (!is_write) {
            if (s_data_phase) {
                for (uint32_t n = 33U; n > 0U; n--) swd_clock_cycle_fast();
            }
            swd_clock_cycle_fast();
        } else {
            swd_clock_cycle_fast();
            if (s_data_phase) {
                swdio_clr();
                GPIOB->CFGHR = cfghr_gpio_tx;
                for (uint32_t n = 33U; n > 0U; n--) swd_clock_cycle_fast();
                swdio_set();
            }
        }
    } else {
        for (uint32_t n = 34U; n > 0U; n--) swd_clock_cycle_fast();
    }
}

SWD_ALWAYS_INLINE uint8_t swd_spi_fast_read_one(uint8_t req_byte, uint32_t *out_val,
                                                uint32_t cfghr_spi_tx, uint32_t cfghr_spi_rx,
                                                uint32_t cfghr_gpio_rx, uint32_t cfghr_gpio_tx,
                                                uint16_t retry_limit, volatile uint8_t *abort_flag)
{
    GPIO_TypeDef *gpiob = GPIOB;
    SPI_TypeDef  *spi   = SWD_SPI_PERIPH;
    const uint32_t clk  = SWD_CLK_PIN;
    uint32_t retry = retry_limit;

    for (;;) {
        gpiob->CFGHR = cfghr_spi_tx;
        spi->DATAR = req_byte;
        uint32_t to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
        (void)spi->DATAR;
        to = 2000U; while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
        gpiob->CFGHR = cfghr_gpio_rx;

        /* 1-cycle Host->Target turnaround + 3-bit ACK (3-nop t_ov + RC margin before INDR) */
        gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;
        gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r0 = gpiob->INDR; gpiob->BSHR = clk;
        gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r1 = gpiob->INDR; gpiob->BSHR = clk;
        gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r2 = gpiob->INDR; gpiob->BSHR = clk;

        uint32_t ack = ((r0 >> 14) & 1U) | ((r1 >> 13) & 2U) | ((r2 >> 12) & 4U);
        if (__builtin_expect(ack == SWD_ACK_OK, 1)) {
            gpiob->CFGHR = cfghr_spi_rx;
            uint32_t val = swd_spi_rx_u32_fast();
            gpiob->CFGHR = cfghr_gpio_rx;

            gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t rp = gpiob->INDR; gpiob->BSHR = clk; /* Parity */
            gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;                            /* Target->Host TA */

            if (__builtin_expect((swd_parity32(val) ^ ((rp >> 14) & 1U)) != 0U, 0)) {
                return 0x08U;
            }
            if (out_val) {
                *out_val = val;
            }
            return SWD_ACK_OK;
        }

        swd_spi_fast_error_cleanup(ack, 0U, cfghr_gpio_tx);
        if (ack == SWD_ACK_WAIT && retry-- && !(*abort_flag)) {
            continue;
        }
        return (uint8_t)ack;
    }
}
#endif

SWD_HOT_O2 uint8_t dap_phy_swd_read_block(uint8_t request, uint8_t *dst_le, uint16_t count,
                                          uint8_t is_ap, uint16_t retry_limit,
                                          volatile uint8_t *abort_flag, uint16_t *done_count)
{
    uint16_t done = 0U;
    uint8_t ack = SWD_ACK_OK;

    if (count == 0U) {
        *done_count = 0U;
        return SWD_ACK_OK;
    }

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1) && defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
    if (s_connected && s_use_spi && s_spi_fast_burst && (s_delay_loops == 0U) &&
        (s_turnaround == 1U) && (s_idle_cycles == 0U)) {
        if ((SWD_CLK_PORT->OUTDR & SWD_CLK_PIN) == 0U) {
            swdio_clr();
            swclk_set();
        }
        const uint32_t cfghr_base    = GPIOB->CFGHR & SWD_SPI_CFGHR_MASK;
        const uint32_t cfghr_spi_tx  = cfghr_base | SWD_SPI_CFGHR_SPI_TX;
        const uint32_t cfghr_spi_rx  = cfghr_base | SWD_SPI_CFGHR_SPI_RX;
        const uint32_t cfghr_gpio_rx = cfghr_base | SWD_SPI_CFGHR_GPIO_RX;
        const uint32_t cfghr_gpio_tx = cfghr_base | SWD_SPI_CFGHR_GPIO_TX;

        uint8_t req_byte    = swd_make_req_byte(request);
        uint8_t rdbuff_byte = swd_make_req_byte(0x0CU | DAP_TRANSFER_RnW);

        if (is_ap) {
            ack = swd_spi_fast_read_one(req_byte, NULL, cfghr_spi_tx, cfghr_spi_rx,
                                        cfghr_gpio_rx, cfghr_gpio_tx, retry_limit, abort_flag);
            if (ack != SWD_ACK_OK) {
                swdio_set();
                GPIOB->CFGHR = cfghr_gpio_tx;
                *done_count = 0U;
                return ack;
            }
        }

        /* Software-pipelined block read: validate previous word's parity before issuing
         * the next request (so parity errors never trigger an extra AP/DP read), and
         * overlap the 32-bit bytewise store inside the next 8-bit SPI2 shift window. */
        GPIO_TypeDef *gpiob = GPIOB;
        SPI_TypeDef  *spi   = SWD_SPI_PERIPH;
        const uint32_t clk  = SWD_CLK_PIN;
        uint32_t has_prev   = 0U;
        uint32_t prev_val   = 0U;
        uint32_t prev_rp    = 0U;

        for (uint16_t i = 0U; i < count; i++) {
            if (has_prev) {
                if (__builtin_expect((swd_parity32(prev_val) ^ ((prev_rp >> 14) & 1U)) != 0U, 0)) {
                    ack = 0x08U;
                    goto read_done;
                }
            }
            uint8_t rb = (is_ap && ((uint16_t)(i + 1U) == count)) ? rdbuff_byte : req_byte;
            uint32_t retry = retry_limit;
            for (;;) {
                gpiob->CFGHR = cfghr_spi_tx;
                spi->DATAR = rb;

                if (has_prev) {
                    has_prev = 0U;
                    dst_le[0] = (uint8_t)(prev_val & 0xFFU);
                    dst_le[1] = (uint8_t)((prev_val >> 8) & 0xFFU);
                    dst_le[2] = (uint8_t)((prev_val >> 16) & 0xFFU);
                    dst_le[3] = (uint8_t)((prev_val >> 24) & 0xFFU);
                    dst_le += 4U;
                    done++;
                }

                uint32_t to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
                (void)spi->DATAR;
                to = 2000U; while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
                gpiob->CFGHR = cfghr_gpio_rx;

                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r0 = gpiob->INDR; gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r1 = gpiob->INDR; gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r2 = gpiob->INDR; gpiob->BSHR = clk;

                uint32_t a = ((r0 >> 14) & 1U) | ((r1 >> 13) & 2U) | ((r2 >> 12) & 4U);
                if (__builtin_expect(a == SWD_ACK_OK, 1)) {
                    gpiob->CFGHR = cfghr_spi_rx;
                    prev_val = swd_spi_rx_u32_fast();
                    gpiob->CFGHR = cfghr_gpio_rx;

                    gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); prev_rp = gpiob->INDR; gpiob->BSHR = clk;
                    gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;
                    has_prev = 1U;
                    ack = SWD_ACK_OK;
                    break;
                }

                swd_spi_fast_error_cleanup(a, 0U, cfghr_gpio_tx);
                if (a == SWD_ACK_WAIT && retry-- && !(*abort_flag)) {
                    continue;
                }
                ack = (uint8_t)a;
                goto read_done;
            }
            if (__builtin_expect(*abort_flag != 0U, 0)) {
                break;
            }
        }

        if (has_prev) {
            if (__builtin_expect((swd_parity32(prev_val) ^ ((prev_rp >> 14) & 1U)) != 0U, 0)) {
                ack = 0x08U;
            } else {
                dst_le[0] = (uint8_t)(prev_val & 0xFFU);
                dst_le[1] = (uint8_t)((prev_val >> 8) & 0xFFU);
                dst_le[2] = (uint8_t)((prev_val >> 16) & 0xFFU);
                dst_le[3] = (uint8_t)((prev_val >> 24) & 0xFFU);
                done++;
            }
        }

read_done:
        swdio_set();
        GPIOB->CFGHR = cfghr_gpio_tx;
        *done_count = done;
        return ack;
    }
#endif

    if (is_ap) {
        ack = swd_xfer_retry_fallback(request, NULL, retry_limit, abort_flag);
        if (ack != SWD_ACK_OK) {
            *done_count = 0U;
            return ack;
        }
    }
    for (uint16_t i = 0U; i < count; i++) {
        uint32_t val = 0U;
        uint8_t r = (is_ap && ((uint16_t)(i + 1U) == count)) ? (uint8_t)(0x0CU | DAP_TRANSFER_RnW) : request;
        ack = swd_xfer_retry_fallback(r, &val, retry_limit, abort_flag);
        if (ack != SWD_ACK_OK) {
            break;
        }
        dst_le[0] = (uint8_t)(val & 0xFFU);
        dst_le[1] = (uint8_t)((val >> 8) & 0xFFU);
        dst_le[2] = (uint8_t)((val >> 16) & 0xFFU);
        dst_le[3] = (uint8_t)((val >> 24) & 0xFFU);
        dst_le += 4U;
        done++;
        if (*abort_flag) {
            break;
        }
    }
    *done_count = done;
    return ack;
}

SWD_HOT_O2 uint8_t dap_phy_swd_write_block(uint8_t request, const uint8_t *src_le, uint16_t count,
                                           uint16_t retry_limit, volatile uint8_t *abort_flag,
                                           uint16_t *done_count)
{
    uint16_t done = 0U;
    uint8_t ack = SWD_ACK_OK;

    if (count == 0U) {
        *done_count = 0U;
        return SWD_ACK_OK;
    }

#if defined(SWD_SPI_DUAL_WIRE) && (SWD_SPI_DUAL_WIRE == 1) && defined(SWD_SPI_BURST_FAST) && (SWD_SPI_BURST_FAST == 1)
    if (s_connected && s_use_spi && s_spi_fast_burst && (s_delay_loops == 0U) &&
        (s_turnaround == 1U) && (s_idle_cycles == 0U)) {
        if ((SWD_CLK_PORT->OUTDR & SWD_CLK_PIN) == 0U) {
            swdio_clr();
            swclk_set();
        }
        const uint32_t cfghr_base    = GPIOB->CFGHR & SWD_SPI_CFGHR_MASK;
        const uint32_t cfghr_spi_tx  = cfghr_base | SWD_SPI_CFGHR_SPI_TX;
        const uint32_t cfghr_gpio_rx = cfghr_base | SWD_SPI_CFGHR_GPIO_RX;
        const uint32_t cfghr_gpio_tx = cfghr_base | SWD_SPI_CFGHR_GPIO_TX;

        /* Software-pipelined block write: load 32-bit word (bytewise, src_le is at req+5
         * which is 1-byte aligned!) and precompute parity BSHR inside the 8-bit SPI2
         * request shift window (~32 free cycles). */
        GPIO_TypeDef *gpiob = GPIOB;
        SPI_TypeDef  *spi   = SWD_SPI_PERIPH;
        const uint32_t clk  = SWD_CLK_PIN;
        uint8_t req_byte    = swd_make_req_byte(request);

        for (uint16_t i = 0U; i < count; i++) {
            uint32_t retry = retry_limit;
            for (;;) {
                gpiob->CFGHR = cfghr_spi_tx;
                spi->DATAR = req_byte;

                uint32_t val = (uint32_t)src_le[0]
                             | ((uint32_t)src_le[1] << 8)
                             | ((uint32_t)src_le[2] << 16)
                             | ((uint32_t)src_le[3] << 24);
                uint32_t par = swd_parity32(val);
                uint32_t par_bshr = (clk << 16)
                                  | (par ? (uint32_t)SWD_DIO_PIN : ((uint32_t)SWD_DIO_PIN << 16));

                uint32_t to = 2000U; while (((spi->STATR & SPI_I2S_FLAG_RXNE) == 0U) && --to) {}
                (void)spi->DATAR;
                to = 2000U; while ((spi->STATR & SPI_I2S_FLAG_BSY) && --to) {}
                gpiob->CFGHR = cfghr_gpio_rx;

                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r0 = gpiob->INDR; gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r1 = gpiob->INDR; gpiob->BSHR = clk;
                gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); uint32_t r2 = gpiob->INDR; gpiob->BSHR = clk;

                uint32_t a = ((r0 >> 14) & 1U) | ((r1 >> 13) & 2U) | ((r2 >> 12) & 4U);
                if (__builtin_expect(a == SWD_ACK_OK, 1)) {
                    gpiob->BCR = clk; __asm volatile ("nop\n\tnop\n\tnop"); gpiob->BSHR = clk;
                    gpiob->CFGHR = cfghr_spi_tx;
                    swd_spi_tx_u32_fast(val);
                    gpiob->CFGHR = cfghr_gpio_tx;
                    gpiob->BSHR = par_bshr;
                    __asm volatile ("nop\n\tnop\n\tnop");
                    gpiob->BSHR = clk;
                    /* 2 idle low cycles after SWD write for strict SW-DPs (e.g. AG32VF303) */
                    gpiob->BCR = clk | SWD_DIO_PIN;
                    __asm volatile ("nop\n\tnop\n\tnop");
                    gpiob->BSHR = clk;
                    gpiob->BCR = clk;
                    __asm volatile ("nop\n\tnop\n\tnop");
                    gpiob->BSHR = clk;
                    ack = SWD_ACK_OK;
                    break;
                }

                swd_spi_fast_error_cleanup(a, 1U, cfghr_gpio_tx);
                if (a == SWD_ACK_WAIT && retry-- && !(*abort_flag)) {
                    continue;
                }
                ack = (uint8_t)a;
                goto write_done;
            }
            src_le += 4U;
            done++;
            if (__builtin_expect(*abort_flag != 0U, 0)) {
                break;
            }
        }
write_done:
        swdio_set();
        GPIOB->CFGHR = cfghr_gpio_tx;
        *done_count = done;
        return ack;
    }
#endif

    for (uint16_t i = 0U; i < count; i++) {
        uint32_t val = (uint32_t)src_le[0]
                     | ((uint32_t)src_le[1] << 8)
                     | ((uint32_t)src_le[2] << 16)
                     | ((uint32_t)src_le[3] << 24);
        src_le += 4U;
        ack = swd_xfer_retry_fallback(request, &val, retry_limit, abort_flag);
        if (ack != SWD_ACK_OK) {
            break;
        }
        done++;
        if (*abort_flag) {
            break;
        }
    }
    *done_count = done;
    return ack;
}
