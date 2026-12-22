#include "dap_phy.h"
#include "board_cfg.h"
#include "gd32f3x0.h"
#ifndef BIT
#define BIT(x) ((uint32_t)((uint32_t)0x01U << (x)))
#endif

/* Direct register macros for PB6 (SWCLK), PB7 (SWDIO), PB5 (nRESET), PA0 (nTRST) */
#define SWCLK_SET()     (GPIO_BOP(GPIOB) = GPIO_PIN_6)
#define SWCLK_CLR()     (GPIO_BC(GPIOB)  = GPIO_PIN_6)
#define SWCLK_IN()      ((GPIO_ISTAT(GPIOB) >> 6) & 1U)

#define SWDIO_SET()     (GPIO_BOP(GPIOB) = GPIO_PIN_7)
#define SWDIO_CLR()     (GPIO_BC(GPIOB)  = GPIO_PIN_7)
#define SWDIO_IN()      ((GPIO_ISTAT(GPIOB) >> 7) & 1U)

#define SWDIO_OUT_EN()  do { \
    uint32_t ctl = GPIO_CTL(GPIOB); \
    ctl = (ctl & ~(3U << (7U * 2U))) | (1U << (7U * 2U)); \
    GPIO_CTL(GPIOB) = ctl; \
} while (0)

#define SWDIO_OUT_DIS() do { \
    uint32_t ctl = GPIO_CTL(GPIOB); \
    ctl &= ~(3U << (7U * 2U)); \
    GPIO_CTL(GPIOB) = ctl; \
} while (0)

#define nRESET_SET()    (GPIO_BOP(GPIOB) = GPIO_PIN_5)
#define nRESET_CLR()    (GPIO_BC(GPIOB)  = GPIO_PIN_5)
#define nRESET_IN()     ((GPIO_ISTAT(GPIOB) >> 5) & 1U)

#define nTRST_SET()     (GPIO_BOP(GPIOA) = GPIO_PIN_0)
#define nTRST_CLR()     (GPIO_BC(GPIOA)  = GPIO_PIN_0)
#define nTRST_IN()      ((GPIO_ISTAT(GPIOA) >> 0) & 1U)

static uint32_t s_clock_delay = 1U;
static uint8_t  s_turnaround  = 1U;
static uint8_t  s_data_phase  = 0U;
static uint8_t  s_idle_cycles = 0U;

static inline void swd_delay(void)
{
    uint32_t n = s_clock_delay;
    while (n--) {
        __asm volatile("nop");
    }
}

void dap_phy_delay_us(uint32_t us)
{
    /* 108 MHz Cortex-M4: ~27 loop iterations per us (4 cycles/iter) */
    uint32_t loops = us * (SystemCoreClock / 4000000U);
    while (loops--) {
        __asm volatile("nop");
    }
}

void dap_phy_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);

    /* PB6 (SWCLK), PB7 (SWDIO): push-pull 50MHz, pull-up */
    gpio_mode_set(GPIOB, GPIO_MODE_OUTPUT, GPIO_PUPD_PULLUP, GPIO_PIN_6 | GPIO_PIN_7);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_6 | GPIO_PIN_7);
    SWCLK_SET();
    SWDIO_SET();

    /* PB5 (nRESET): open-drain + pull-up, released high */
    gpio_mode_set(GPIOB, GPIO_MODE_OUTPUT, GPIO_PUPD_PULLUP, GPIO_PIN_5);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_OD, GPIO_OSPEED_50MHZ, GPIO_PIN_5);
    nRESET_SET();

    /* PA0 (nTRST): open-drain + pull-up, released high */
    gpio_mode_set(GPIOA, GPIO_MODE_OUTPUT, GPIO_PUPD_PULLUP, GPIO_PIN_0);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_OD, GPIO_OSPEED_50MHZ, GPIO_PIN_0);
    nTRST_SET();
}

void dap_phy_deinit(void)
{
    gpio_mode_set(GPIOB, GPIO_MODE_INPUT, GPIO_PUPD_PULLUP, GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7);
    gpio_mode_set(GPIOA, GPIO_MODE_INPUT, GPIO_PUPD_PULLUP, GPIO_PIN_0);
}

void dap_phy_set_clock(uint32_t clock_hz)
{
    if (clock_hz == 0U) {
        s_clock_delay = 10U;
        return;
    }
    if (clock_hz < 1000U) {
        clock_hz = 1000U;
    }
    if (clock_hz >= (SystemCoreClock / 2U)) {
        s_clock_delay = 0U;
        return;
    }
    /* Half-period cycles minus ~12 cycles of GPIO overhead */
    uint32_t half_cyc = SystemCoreClock / (2U * clock_hz);
    if (half_cyc <= 12U) {
        s_clock_delay = 0U;
    } else {
        s_clock_delay = (half_cyc - 12U) / 4U;
    }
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

static inline uint8_t read_swj_pins_now(void)
{
    uint8_t v = 0U;
    if (SWCLK_IN())  v |= DAP_SWJ_SWCLK_TCK;
    if (SWDIO_IN())  v |= DAP_SWJ_SWDIO_TMS;
    if (nTRST_IN())  v |= DAP_SWJ_nTRST;
    if (nRESET_IN()) v |= DAP_SWJ_nRESET;
    return v;
}

uint8_t dap_phy_swj_pins(uint8_t pin_out, uint8_t pin_sel, uint32_t wait_us)
{
    pin_sel &= (DAP_SWJ_SWCLK_TCK | DAP_SWJ_SWDIO_TMS | DAP_SWJ_nTRST | DAP_SWJ_nRESET);

    if (pin_sel & DAP_SWJ_SWCLK_TCK) {
        if (pin_out & DAP_SWJ_SWCLK_TCK) SWCLK_SET(); else SWCLK_CLR();
    }
    if (pin_sel & DAP_SWJ_SWDIO_TMS) {
        SWDIO_OUT_EN();
        if (pin_out & DAP_SWJ_SWDIO_TMS) SWDIO_SET(); else SWDIO_CLR();
    }
    if (pin_sel & DAP_SWJ_nTRST) {
        if (pin_out & DAP_SWJ_nTRST) nTRST_SET(); else nTRST_CLR();
    }
    if (pin_sel & DAP_SWJ_nRESET) {
        if (pin_out & DAP_SWJ_nRESET) nRESET_SET(); else nRESET_CLR();
    }

    if (wait_us > 3000000U) {
        wait_us = 3000000U; /* CMSIS-DAP spec max wait = 3 s */
    }
    while (wait_us > 0U) {
        uint8_t cur = read_swj_pins_now();
        if (((cur ^ pin_out) & pin_sel) == 0U) {
            return cur;
        }
        uint32_t step = (wait_us > 10U) ? 10U : wait_us;
        dap_phy_delay_us(step);
        wait_us -= step;
    }
    return read_swj_pins_now();
}

static inline void swd_write_bit(uint32_t bit)
{
    if (bit & 1U) SWDIO_SET(); else SWDIO_CLR();
    SWCLK_CLR();
    swd_delay();
    SWCLK_SET();
    swd_delay();
}

static inline uint32_t swd_read_bit(void)
{
    SWCLK_CLR();
    swd_delay();
    uint32_t bit = SWDIO_IN();
    SWCLK_SET();
    swd_delay();
    return bit;
}

static inline void swd_clock_cycle(void)
{
    SWCLK_CLR();
    swd_delay();
    SWCLK_SET();
    swd_delay();
}

void dap_phy_swj_sequence(uint32_t bit_count, const uint8_t *data)
{
    SWDIO_OUT_EN();
    uint32_t idx = 0U;
    while (bit_count > 0U) {
        uint8_t byte = data[idx++];
        uint32_t n = (bit_count >= 8U) ? 8U : bit_count;
        for (uint32_t i = 0U; i < n; i++) {
            swd_write_bit(byte);
            byte >>= 1;
        }
        bit_count -= n;
    }
}

void dap_phy_swd_sequence_out(uint32_t bit_count, const uint8_t *data)
{
    dap_phy_swj_sequence(bit_count, data);
}

void dap_phy_swd_sequence_in(uint32_t bit_count, uint8_t *data)
{
    SWDIO_OUT_DIS();
    uint32_t idx = 0U;
    while (bit_count > 0U) {
        uint8_t byte = 0U;
        uint32_t n = (bit_count >= 8U) ? 8U : bit_count;
        for (uint32_t i = 0U; i < n; i++) {
            byte |= (uint8_t)(swd_read_bit() << i);
        }
        data[idx++] = byte;
        bit_count -= n;
    }
}

static uint32_t parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    v &= 0x0FU;
    return (0x6996U >> v) & 1U;
}

static inline void swd_write_bit_fast(uint32_t bit)
{
    if (bit & 1U) {
        GPIO_BOP(GPIOB) = GPIO_PIN_7 | (GPIO_PIN_6 << 16);
    } else {
        GPIO_BC(GPIOB)  = GPIO_PIN_6 | GPIO_PIN_7;
    }
    __asm volatile("nop");
    GPIO_BOP(GPIOB) = GPIO_PIN_6;
}

static inline uint32_t swd_read_bit_fast(void)
{
    GPIO_BC(GPIOB) = GPIO_PIN_6;
    __asm volatile("nop");
    uint32_t bit = (GPIO_ISTAT(GPIOB) >> 7) & 1U;
    GPIO_BOP(GPIOB) = GPIO_PIN_6;
    return bit;
}

static inline void swd_clock_fast(void)
{
    GPIO_BC(GPIOB) = GPIO_PIN_6;
    __asm volatile("nop");
    GPIO_BOP(GPIOB) = GPIO_PIN_6;
}

static uint8_t swd_transfer_fast(uint8_t request, uint32_t *data)
{
    uint32_t bit;
    uint32_t parity = 0U;

    /* Packet Request (8 bits) */
    SWDIO_OUT_EN();
    swd_write_bit_fast(1U);
    bit = (request >> 0) & 1U; swd_write_bit_fast(bit); parity ^= bit;
    bit = (request >> 1) & 1U; swd_write_bit_fast(bit); parity ^= bit;
    bit = (request >> 2) & 1U; swd_write_bit_fast(bit); parity ^= bit;
    bit = (request >> 3) & 1U; swd_write_bit_fast(bit); parity ^= bit;
    swd_write_bit_fast(parity);
    swd_write_bit_fast(0U);
    swd_write_bit_fast(1U);

    /* Turnaround */
    SWDIO_OUT_DIS();
    for (uint8_t t = 0U; t < s_turnaround; t++) {
        swd_clock_fast();
    }

    /* Acknowledge (3 bits LSB first) */
    uint8_t ack = (uint8_t)swd_read_bit_fast();
    ack |= (uint8_t)(swd_read_bit_fast() << 1);
    ack |= (uint8_t)(swd_read_bit_fast() << 2);

    if (ack == SWD_ACK_OK) {
        if (request & DAP_TRANSFER_RnW) {
            uint32_t val = 0U;
            for (uint32_t i = 0U; i < 32U; i += 4U) {
                val |= (swd_read_bit_fast() << (i + 0U));
                val |= (swd_read_bit_fast() << (i + 1U));
                val |= (swd_read_bit_fast() << (i + 2U));
                val |= (swd_read_bit_fast() << (i + 3U));
            }
            uint32_t rx_par = swd_read_bit_fast();
            for (uint8_t t = 0U; t < s_turnaround; t++) {
                swd_clock_fast();
            }
            SWDIO_OUT_EN();
            if (data) {
                *data = val;
            }
            if (rx_par != parity32(val)) {
                ack |= 0x08U;
            }
            if (s_idle_cycles > 0U) {
                SWDIO_CLR();
                for (uint8_t c = 0U; c < s_idle_cycles; c++) {
                    swd_clock_fast();
                }
            }
            SWDIO_SET();
            return ack;
        } else {
            for (uint8_t t = 0U; t < s_turnaround; t++) {
                swd_clock_fast();
            }
            SWDIO_OUT_EN();
            uint32_t val = data ? *data : 0U;
            uint32_t tx_par = parity32(val);
            uint32_t v = val;
            for (uint32_t i = 0U; i < 8U; i++) {
                swd_write_bit_fast(v); v >>= 1;
                swd_write_bit_fast(v); v >>= 1;
                swd_write_bit_fast(v); v >>= 1;
                swd_write_bit_fast(v); v >>= 1;
            }
            swd_write_bit_fast(tx_par);

            /* Enforce >= 2 idle cycles after SWD write for target write-commit safety */
            uint8_t idle = (s_idle_cycles < 2U) ? 2U : s_idle_cycles;
            SWDIO_CLR();
            for (uint8_t c = 0U; c < idle; c++) {
                swd_clock_fast();
            }
            SWDIO_SET();
            return ack;
        }
    }

    /* WAIT or FAULT */
    if (ack == SWD_ACK_WAIT || ack == SWD_ACK_FAULT) {
        if (s_data_phase && (request & DAP_TRANSFER_RnW)) {
            for (uint32_t i = 0U; i < 33U; i++) {
                swd_clock_fast();
            }
        }
        for (uint8_t t = 0U; t < s_turnaround; t++) {
            swd_clock_fast();
        }
        SWDIO_OUT_EN();
        if (s_data_phase && !(request & DAP_TRANSFER_RnW)) {
            SWDIO_CLR();
            for (uint32_t i = 0U; i < 33U; i++) {
                swd_clock_fast();
            }
        }
        SWDIO_SET();
        return ack;
    }

    for (uint32_t i = 0U; i < (uint32_t)(s_turnaround + 33U); i++) {
        swd_clock_fast();
    }
    SWDIO_OUT_EN();
    SWDIO_SET();
    return ack;
}

uint8_t dap_phy_swd_transfer(uint8_t request, uint32_t *data)
{
    if (s_clock_delay == 0U) {
        return swd_transfer_fast(request, data);
    }

    uint32_t bit;
    uint32_t parity = 0U;

    /* Packet Request (8 bits): Start=1, APnDP, RnW, A2, A3, Parity, Stop=0, Park=1 */
    SWDIO_OUT_EN();
    swd_write_bit(1U);
    bit = (request >> 0) & 1U; swd_write_bit(bit); parity ^= bit;
    bit = (request >> 1) & 1U; swd_write_bit(bit); parity ^= bit;
    bit = (request >> 2) & 1U; swd_write_bit(bit); parity ^= bit;
    bit = (request >> 3) & 1U; swd_write_bit(bit); parity ^= bit;
    swd_write_bit(parity);
    swd_write_bit(0U);
    swd_write_bit(1U);

    /* Turnaround */
    SWDIO_OUT_DIS();
    for (uint8_t t = 0U; t < s_turnaround; t++) {
        swd_clock_cycle();
    }

    /* Acknowledge (3 bits LSB first) */
    uint8_t ack = 0U;
    ack |= (uint8_t)(swd_read_bit() << 0);
    ack |= (uint8_t)(swd_read_bit() << 1);
    ack |= (uint8_t)(swd_read_bit() << 2);

    if (ack == SWD_ACK_OK) {
        if (request & DAP_TRANSFER_RnW) {
            uint32_t val = 0U;
            for (uint32_t i = 0U; i < 32U; i++) {
                val |= (swd_read_bit() << i);
            }
            uint32_t rx_par = swd_read_bit();
            for (uint8_t t = 0U; t < s_turnaround; t++) {
                swd_clock_cycle();
            }
            SWDIO_OUT_EN();
            if (data) {
                *data = val;
            }
            if (rx_par != parity32(val)) {
                ack |= 0x08U; /* Parity error */
            }
        } else {
            for (uint8_t t = 0U; t < s_turnaround; t++) {
                swd_clock_cycle();
            }
            SWDIO_OUT_EN();
            uint32_t val = data ? *data : 0U;
            uint32_t tx_par = parity32(val);
            for (uint32_t i = 0U; i < 32U; i++) {
                swd_write_bit(val >> i);
            }
            swd_write_bit(tx_par);
        }

        /* Idle cycles */
        SWDIO_CLR();
        for (uint8_t c = 0U; c < s_idle_cycles; c++) {
            swd_clock_cycle();
        }
        SWDIO_SET();
        return ack;
    }

    /* WAIT or FAULT */
    if (ack == SWD_ACK_WAIT || ack == SWD_ACK_FAULT) {
        if (s_data_phase && (request & DAP_TRANSFER_RnW)) {
            for (uint32_t i = 0U; i < 33U; i++) {
                swd_clock_cycle();
            }
        }
        for (uint8_t t = 0U; t < s_turnaround; t++) {
            swd_clock_cycle();
        }
        SWDIO_OUT_EN();
        if (s_data_phase && !(request & DAP_TRANSFER_RnW)) {
            SWDIO_CLR();
            for (uint32_t i = 0U; i < 33U; i++) {
                swd_clock_cycle();
            }
        }
        SWDIO_SET();
        return ack;
    }

    /* Protocol error */
    for (uint32_t i = 0U; i < (uint32_t)(s_turnaround + 33U); i++) {
        swd_clock_cycle();
    }
    SWDIO_OUT_EN();
    SWDIO_SET();
    return ack;
}

static uint8_t swd_transfer_retry(uint8_t request, uint32_t *data,
                                  uint16_t retry_limit, volatile uint8_t *abort_flag)
{
    uint16_t retry = retry_limit;
    uint8_t ack;
    do {
        ack = dap_phy_swd_transfer(request, data);
        if (ack != SWD_ACK_WAIT) {
            break;
        }
        if (abort_flag && *abort_flag) {
            break;
        }
    } while (retry-- > 0U);
    return ack;
}

uint8_t dap_phy_swd_read_block(uint8_t request, uint8_t *dst_le, uint16_t count,
                               uint8_t is_ap, uint16_t retry_limit,
                               volatile uint8_t *abort_flag, uint16_t *done_count)
{
    uint32_t val = 0U;
    uint8_t ack = SWD_ACK_OK;
    uint16_t done = 0U;

    if (count == 0U) {
        if (done_count) *done_count = 0U;
        return SWD_ACK_OK;
    }

    if (is_ap) {
        /* Pipeline AP read: issue initial dummy read */
        ack = swd_transfer_retry(request, &val, retry_limit, abort_flag);
        if (ack != SWD_ACK_OK) {
            if (done_count) *done_count = 0U;
            return ack;
        }
        for (uint16_t i = 0U; i < (uint16_t)(count - 1U); i++) {
            if (abort_flag && *abort_flag) break;
            ack = swd_transfer_retry(request, &val, retry_limit, abort_flag);
            if (ack != SWD_ACK_OK) {
                if (done_count) *done_count = done;
                return ack;
            }
            dst_le[0] = (uint8_t)(val & 0xFFU);
            dst_le[1] = (uint8_t)((val >> 8) & 0xFFU);
            dst_le[2] = (uint8_t)((val >> 16) & 0xFFU);
            dst_le[3] = (uint8_t)((val >> 24) & 0xFFU);
            dst_le += 4;
            done++;
        }
        /* Final RDBUFF read (DP addr 0x0C, RnW=1 -> req=0x0E) */
        ack = swd_transfer_retry(0x0EU, &val, retry_limit, abort_flag);
        if (ack == SWD_ACK_OK) {
            dst_le[0] = (uint8_t)(val & 0xFFU);
            dst_le[1] = (uint8_t)((val >> 8) & 0xFFU);
            dst_le[2] = (uint8_t)((val >> 16) & 0xFFU);
            dst_le[3] = (uint8_t)((val >> 24) & 0xFFU);
            done++;
        }
    } else {
        for (uint16_t i = 0U; i < count; i++) {
            if (abort_flag && *abort_flag) break;
            ack = swd_transfer_retry(request, &val, retry_limit, abort_flag);
            if (ack != SWD_ACK_OK) break;
            dst_le[0] = (uint8_t)(val & 0xFFU);
            dst_le[1] = (uint8_t)((val >> 8) & 0xFFU);
            dst_le[2] = (uint8_t)((val >> 16) & 0xFFU);
            dst_le[3] = (uint8_t)((val >> 24) & 0xFFU);
            dst_le += 4;
            done++;
        }
    }

    if (done_count) *done_count = done;
    return ack;
}

uint8_t dap_phy_swd_write_block(uint8_t request, const uint8_t *src_le, uint16_t count,
                                uint16_t retry_limit, volatile uint8_t *abort_flag,
                                uint16_t *done_count)
{
    uint8_t ack = SWD_ACK_OK;
    uint16_t done = 0U;

    for (uint16_t i = 0U; i < count; i++) {
        if (abort_flag && *abort_flag) break;
        uint32_t val = (uint32_t)src_le[0] |
                       ((uint32_t)src_le[1] << 8) |
                       ((uint32_t)src_le[2] << 16) |
                       ((uint32_t)src_le[3] << 24);
        ack = swd_transfer_retry(request, &val, retry_limit, abort_flag);
        if (ack != SWD_ACK_OK) break;
        src_le += 4;
        done++;
    }

    if (done_count) *done_count = done;
    return ack;
}
