#include "dap_transport.h"
#include "dap_core.h"
#include "board_cfg.h"
#include "usbd_core.h"
#include <string.h>

extern void cdc_uart_poll(uint8_t busid) __attribute__((weak));
extern volatile uint32_t g_ms_tick;
extern int usbd_dwc2_abort_in(uint8_t busid, uint8_t ep) __attribute__((weak));

#if (DAP_PACKET_COUNT < 1U) || ((DAP_PACKET_COUNT & (DAP_PACKET_COUNT - 1U)) != 0U)
#error "DAP_PACKET_COUNT must be a power of 2 >= 1"
#endif

#define DAP_RING_MASK   (DAP_PACKET_COUNT - 1U)
#define DAP_ORPHAN_IN_TIMEOUT_MS 1000U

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
static volatile uint32_t s_tx_started_ms  = 0U;

static volatile uint8_t  s_reset_pending  = 0U;
static volatile uint8_t  s_reopen_pending = 0U;
static volatile uint8_t  s_clr_halt_in    = 0U;
static volatile uint8_t  s_clr_halt_out   = 0U;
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
    s_reopen_pending = 0U;
    s_clr_halt_in   = 0U;
    s_clr_halt_out  = 0U;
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
    s_reopen_pending = 0U;
    s_clr_halt_in   = 0U;
    s_clr_halt_out  = 0U;
    s_session_gen++;
    s_rx_head       = 0U;
    s_rx_tail       = 0U;
    s_rx_armed      = 0U;
    s_tx_head       = 0U;
    s_tx_tail       = 0U;
    s_tx_busy       = 0U;
}

void dap_transport_on_set_interface(void)
{
    /* CherryUSB usbd_set_interface(alt=0) closes endpoints; defer safe reopen + reset to main loop. */
    s_reopen_pending = 1U;
    s_session_gen++;
}

void dap_transport_on_clr_halt(uint8_t ep)
{
    if (ep & 0x80U) {
        s_clr_halt_in = 1U;
    } else {
        s_clr_halt_out = 1U;
    }
}

void dap_transport_on_rx_isr(uint8_t busid, uint8_t out_ep, uint32_t len)
{
    if (len == 0U) {
        if ((s_rx_head - s_rx_tail) < DAP_PACKET_COUNT) {
            s_rx_armed = 1U;
            if (usbd_ep_start_read(busid, out_ep, s_rx_buf[s_rx_head & DAP_RING_MASK], s_packet_size) < 0) {
                s_rx_armed = 0U;
            }
        } else {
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
        if ((s_rx_head - s_rx_tail) < DAP_PACKET_COUNT) {
            s_rx_armed = 1U;
            if (usbd_ep_start_read(busid, out_ep, s_rx_buf[slot], s_packet_size) < 0) {
                s_rx_armed = 0U;
            }
        } else {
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
        s_tx_started_ms = g_ms_tick;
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
        s_tx_started_ms = g_ms_tick;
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
#ifdef BOARD_GD32F350G8
    uint32_t pm = __get_PRIMASK();
    __disable_irq();
    return pm;
#else
    NVIC_DisableIRQ(USB_IRQ_NUM);
    return 0U;
#endif
}

static inline void dap_usb_irq_unlock(uint32_t flags)
{
#ifdef BOARD_GD32F350G8
    __set_PRIMASK(flags);
#else
    (void)flags;
    NVIC_EnableIRQ(USB_IRQ_NUM);
#endif
}

void dap_transport_poll(uint8_t busid, uint8_t in_ep, uint8_t out_ep)
{
    if (s_reset_pending) {
        uint32_t flags = dap_usb_irq_lock();
        s_reset_pending = 0U;
        dap_usb_irq_unlock(flags);
        dap_core_reset();
        return;
    }

    if (s_reopen_pending) {
        if (usbd_dwc2_abort_in) {
            (void)usbd_dwc2_abort_in(busid, in_ep);
        }
        struct usb_endpoint_descriptor ep_out_desc = {
            .bLength = 7U, .bDescriptorType = USB_DESCRIPTOR_TYPE_ENDPOINT,
            .bEndpointAddress = out_ep, .bmAttributes = USB_ENDPOINT_TYPE_BULK,
            .wMaxPacketSize = s_packet_size, .bInterval = 0U
        };
        struct usb_endpoint_descriptor ep_in_desc = {
            .bLength = 7U, .bDescriptorType = USB_DESCRIPTOR_TYPE_ENDPOINT,
            .bEndpointAddress = in_ep, .bmAttributes = USB_ENDPOINT_TYPE_BULK,
            .wMaxPacketSize = s_packet_size, .bInterval = 0U
        };
        uint32_t flags = dap_usb_irq_lock();
        s_reopen_pending = 0U;
        s_clr_halt_in = 0U;
        s_clr_halt_out = 0U;
        s_rx_head = 0U;
        s_rx_tail = 0U;
        s_rx_armed = 0U;
        s_tx_head = 0U;
        s_tx_tail = 0U;
        s_tx_busy = 0U;
        (void)usbd_ep_open(busid, &ep_out_desc);
        (void)usbd_ep_open(busid, &ep_in_desc);
        dap_try_arm_rx_locked(busid, out_ep);
        dap_usb_irq_unlock(flags);
        return;
    }

    if (s_clr_halt_in) {
        if (usbd_dwc2_abort_in) {
            (void)usbd_dwc2_abort_in(busid, in_ep);
        }
        uint32_t flags = dap_usb_irq_lock();
        s_clr_halt_in = 0U;
        s_tx_tail = s_tx_head;
        s_tx_busy = 0U;
        dap_usb_irq_unlock(flags);
    }

    if (s_clr_halt_out) {
        uint32_t flags = dap_usb_irq_lock();
        s_clr_halt_out = 0U;
        s_rx_armed = 0U;
        dap_try_arm_rx_locked(busid, out_ep);
        dap_usb_irq_unlock(flags);
    }

#if (DAP_PACKET_COUNT == 1U)
    /* Single-slot orphan IN recovery: if host abandoned reading an old EP2 IN response
     * for >= 1s and already sent a new OUT request, safely abort EP2 IN and free TX slot. */
    if (s_tx_busy && (s_tx_head != s_tx_tail) && (s_rx_head != s_rx_tail) &&
        ((uint32_t)(g_ms_tick - s_tx_started_ms) >= DAP_ORPHAN_IN_TIMEOUT_MS)) {
        if (usbd_dwc2_abort_in && (usbd_dwc2_abort_in(busid, in_ep) == 0)) {
            uint32_t flags = dap_usb_irq_lock();
            if (s_tx_busy && (s_tx_head != s_tx_tail)) {
                s_tx_tail = s_tx_head;
                s_tx_busy = 0U;
            }
            dap_usb_irq_unlock(flags);
        }
    }
#endif

    /* Self-heal any previously deferred RX arm or queued TX kick independently of new RX. */
    uint32_t flags = dap_usb_irq_lock();
    dap_try_kick_tx_locked(busid, in_ep);
    dap_try_arm_rx_locked(busid, out_ep);
    dap_usb_irq_unlock(flags);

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

        flags = dap_usb_irq_lock();
        if (s_reset_pending || (s_session_gen != gen)) {
            dap_usb_irq_unlock(flags);
            break;
        }
        s_rx_tail++;
        dap_try_arm_rx_locked(busid, out_ep);
        if (resp_len > 0U) {
            s_tx_len[tx_slot] = (uint16_t)resp_len;
            s_tx_head++;
        }
        dap_try_kick_tx_locked(busid, in_ep);
        dap_usb_irq_unlock(flags);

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
