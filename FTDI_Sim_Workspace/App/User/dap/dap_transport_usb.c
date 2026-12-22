#include "dap_transport.h"
#include "dap_core.h"
#include "board_cfg.h"
#include "ch32v30x.h"
#include "usbd_core.h"
#include <string.h>

extern void cdc_uart_poll(uint8_t busid) __attribute__((weak));

#if (DAP_PACKET_COUNT < 1U) || ((DAP_PACKET_COUNT & (DAP_PACKET_COUNT - 1U)) != 0U)
#error "DAP_PACKET_COUNT must be a power of 2 >= 1"
#endif

#define DAP_RING_MASK   (DAP_PACKET_COUNT - 1U)

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_rx_buf[DAP_PACKET_COUNT][DAP_MAX_PACKET_SIZE];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_tx_buf[DAP_PACKET_COUNT][DAP_MAX_PACKET_SIZE];
static uint16_t s_rx_len[DAP_PACKET_COUNT];
static uint16_t s_tx_len[DAP_PACKET_COUNT];

static volatile uint32_t s_rx_head        = 0U;
static volatile uint32_t s_rx_tail        = 0U;
static volatile uint8_t  s_rx_armed       = 0U;

static volatile uint32_t s_tx_head        = 0U;
static volatile uint32_t s_tx_tail        = 0U;
static volatile uint8_t  s_tx_busy        = 0U;

static volatile uint8_t  s_reset_pending  = 0U;
static volatile uint32_t s_session_gen    = 0U;
static volatile uint16_t s_packet_size    = DAP_MAX_PACKET_SIZE;

void dap_transport_init(uint16_t packet_size, const char *serial_str)
{
    dap_core_init();
    s_packet_size = (packet_size >= 64U && packet_size <= DAP_MAX_PACKET_SIZE)
                    ? packet_size : DAP_MAX_PACKET_SIZE;
    dap_core_set_packet_size(s_packet_size);
    dap_core_set_serial(serial_str);
    s_session_gen++;
    s_rx_head       = 0U;
    s_rx_tail       = 0U;
    s_rx_armed      = 0U;
    s_tx_head       = 0U;
    s_tx_tail       = 0U;
    s_tx_busy       = 0U;
    /* Preserve s_reset_pending if an earlier USB Reset ISR deferred dap_phy_deinit(). */
}

void dap_transport_start_rx(uint8_t busid, uint8_t out_ep)
{
    s_rx_armed = 1U;
    if (usbd_ep_start_read(busid, out_ep, s_rx_buf[s_rx_head & DAP_RING_MASK], s_packet_size) < 0) {
        s_rx_armed = 0U;
    }
}

void dap_transport_reset(void)
{
    /* Defer dap_core_reset() / dap_phy_deinit() to main-loop dap_transport_poll()
     * so USB HS Reset ISR never disables SPI2 or races GPIOB->CFGHR mid-transfer. */
    s_reset_pending = 1U;
    s_session_gen++;
    s_rx_head       = 0U;
    s_rx_tail       = 0U;
    s_rx_armed      = 0U;
    s_tx_head       = 0U;
    s_tx_tail       = 0U;
    s_tx_busy       = 0U;
}

void dap_transport_on_rx_isr(uint8_t busid, uint8_t out_ep, uint32_t len)
{
    if (len == 0U) {
        s_rx_armed = 1U;
        if (usbd_ep_start_read(busid, out_ep, s_rx_buf[s_rx_head & DAP_RING_MASK], s_packet_size) < 0) {
            s_rx_armed = 0U;
        }
        return;
    }
    if (len > s_packet_size) {
        len = s_packet_size;
    }

    uint32_t slot = s_rx_head & DAP_RING_MASK;
    /* CMSIS-DAP v2: ID_DAP_TransferAbort (0x07) has no response and must preempt
     * any in-progress DAP_Transfer / DAP_TransferBlock immediately from ISR context. */
    if (s_rx_buf[slot][0] == 0x07U) {
        dap_core_set_transfer_abort();
        s_rx_armed = 1U;
        if (usbd_ep_start_read(busid, out_ep, s_rx_buf[slot], s_packet_size) < 0) {
            s_rx_armed = 0U;
        }
        return;
    }

    s_rx_len[slot] = (uint16_t)len;
    s_rx_head++;

    if ((s_rx_head - s_rx_tail) < DAP_PACKET_COUNT) {
        s_rx_armed = 1U;
        if (usbd_ep_start_read(busid, out_ep, s_rx_buf[s_rx_head & DAP_RING_MASK], s_packet_size) < 0) {
            s_rx_armed = 0U;
        }
    } else {
        s_rx_armed = 0U;
    }
}

void dap_transport_on_tx_done_isr(uint8_t busid, uint8_t in_ep)
{
    if (s_tx_tail != s_tx_head) {
        s_tx_tail++;
    }
    if (s_tx_tail != s_tx_head) {
        uint32_t slot = s_tx_tail & DAP_RING_MASK;
        if (usbd_ep_start_write(busid, in_ep, s_tx_buf[slot], s_tx_len[slot]) < 0) {
            s_tx_busy = 0U;
        }
    } else {
        s_tx_busy = 0U;
    }
}

static void dap_try_kick_tx_locked(uint8_t busid, uint8_t in_ep)
{
    if (!s_tx_busy && (s_tx_tail != s_tx_head)) {
        s_tx_busy = 1U;
        uint32_t send_slot = s_tx_tail & DAP_RING_MASK;
        if (usbd_ep_start_write(busid, in_ep, s_tx_buf[send_slot], s_tx_len[send_slot]) < 0) {
            s_tx_busy = 0U;
        }
    }
}

static void dap_try_arm_rx_locked(uint8_t busid, uint8_t out_ep)
{
    if (!s_rx_armed && ((s_rx_head - s_rx_tail) < DAP_PACKET_COUNT)) {
        s_rx_armed = 1U;
        if (usbd_ep_start_read(busid, out_ep, s_rx_buf[s_rx_head & DAP_RING_MASK], s_packet_size) < 0) {
            s_rx_armed = 0U;
        }
    }
}

static inline uint32_t dap_usb_irq_lock(void)
{
    uint32_t gintenr;
    __asm volatile ("csrr %0, 0x800" : "=r" (gintenr));
    __asm volatile ("csrc 0x800, %0" : : "r" (0x88U) : "memory");
    __asm volatile ("fence.i");
    return gintenr;
}

static inline void dap_usb_irq_unlock(uint32_t gintenr)
{
    __asm volatile ("csrw 0x800, %0" : : "r" (gintenr) : "memory");
}

void dap_transport_poll(uint8_t busid, uint8_t in_ep, uint8_t out_ep)
{
    if (s_reset_pending) {
        uint32_t irq_state = dap_usb_irq_lock();
        s_reset_pending = 0U;
        dap_usb_irq_unlock(irq_state);
        dap_core_reset();
        return;
    }

    /* Self-heal any previously deferred RX arm or queued TX kick independently of new RX.
     * Fast-check outside lock so idle DAP does not flush I-Cache (fence.i) every main-loop tick. */
    if ((!s_tx_busy && (s_tx_tail != s_tx_head)) ||
        (!s_rx_armed && ((s_rx_head - s_rx_tail) < DAP_PACKET_COUNT))) {
        uint32_t irq_state = dap_usb_irq_lock();
        dap_try_kick_tx_locked(busid, in_ep);
        dap_try_arm_rx_locked(busid, out_ep);
        dap_usb_irq_unlock(irq_state);
    }

    /* Execute up to 2 queued packets per poll iteration and service UART between packets
     * so 3-interface full-load concurrency (JTAG + 6 Mbps UART + 36 MHz SWD) stays bounded. */
    uint32_t budget = 2U;
    while (budget-- && (s_rx_head != s_rx_tail) && ((s_tx_head - s_tx_tail) < DAP_PACKET_COUNT)) {
        uint32_t gen      = s_session_gen;
        uint32_t rx_slot  = s_rx_tail & DAP_RING_MASK;
        uint32_t req_len  = s_rx_len[rx_slot];
        uint8_t  req_cmd  = (req_len > 0U) ? s_rx_buf[rx_slot][0] : 0U;
        uint32_t tx_slot  = s_tx_head & DAP_RING_MASK;
        uint32_t resp_len = dap_core_execute(s_rx_buf[rx_slot], req_len, s_tx_buf[tx_slot], s_packet_size);

        uint32_t irq_state = dap_usb_irq_lock();
        if (s_reset_pending || (s_session_gen != gen)) {
            dap_usb_irq_unlock(irq_state);
            break;
        }
        s_rx_tail++;
        dap_try_arm_rx_locked(busid, out_ep);
        if (resp_len > 0U) {
            s_tx_len[tx_slot] = (uint16_t)resp_len;
            s_tx_head++;
        }
        dap_try_kick_tx_locked(busid, in_ep);
        dap_usb_irq_unlock(irq_state);

        if (cdc_uart_poll) {
            cdc_uart_poll(busid);
        }

        /* Yield immediately after potentially long blocking commands (Delay / SWJ_Pins /
         * QueueCommands / ExecuteCommands) so waits cannot stack near the 12.8s IWDG limit. */
        if (req_cmd == 0x09U || req_cmd == 0x10U || req_cmd == 0x7EU || req_cmd == 0x7FU) {
            break;
        }
    }
}
