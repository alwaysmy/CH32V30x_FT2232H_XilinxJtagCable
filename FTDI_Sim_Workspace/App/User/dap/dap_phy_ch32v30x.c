#include "dap_phy.h"
#include "board_cfg.h"
#include "ch32v30x.h"

/* ============================================================================
 * CH32V30x SWD Wire PHY Backend (PB13=SWCLK, PB15=SWDIO, PB14=MISO, PB12=nRST)
 * Supports SWD_SPI_DUAL_WIRE=0 (single-wire PB15) and SWD_SPI_DUAL_WIRE=1 (PB15+PB14)
 * ============================================================================ */

static uint32_t s_delay_loops = 12U; /* ~1 MHz default at 144 MHz */
static uint8_t  s_turnaround  = 1U;
static uint8_t  s_data_phase  = 0U;
static uint8_t  s_idle_cycles = 0U;
static uint8_t  s_connected   = 0U;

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
SWD_ALWAYS_INLINE void swdio_in_pu(void)  { SWD_DIO_PORT->BSHR = SWD_DIO_PIN; swd_gpio_cfg(SWD_DIO_PORT, SWD_DIO_PIN, 0x8U); }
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
    __asm volatile ("nop\nnop");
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

SWD_ALWAYS_INLINE void swd_clock_cycle(void)
{
    swclk_clr();
    if (s_delay_loops) swd_half_delay();
    swclk_set();
    if (s_delay_loops) swd_half_delay();
}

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
#endif
    s_connected = 1U;
}

void dap_phy_deinit(void)
{
    if (!s_connected) return;
    swclk_in_pu();
    swdio_in_pu();
    nrst_set();
    s_connected = 0U;
}

void dap_phy_set_clock(uint32_t clock_hz)
{
    if (clock_hz == 0U) clock_hz = 1000000U;
    if (clock_hz > 10000000U) {
        s_delay_loops = 0U;
        return;
    }
    /* Each half-period loop takes ~4 cycles plus GPIO overhead (~12 cycles) */
    uint32_t half_cycles = SystemCoreClock / (2U * clock_hz);
    s_delay_loops = (half_cycles > 14U) ? ((half_cycles - 14U) / 4U) : 0U;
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

    /* 1. Packet Request (8 bits): Start(1), APnDP, RnW, A2, A3, Parity, Stop(0), Park(1) */
    swdio_out_pp();
    parity = ((request >> 0) + (request >> 1) + (request >> 2) + (request >> 3)) & 1U;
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

        /* Idle cycles */
        swdio_clr();
        for (n = s_idle_cycles; n > 0U; n--) {
            swd_clock_cycle();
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
