#include "dap_transport.h"
#include "dap_core.h"
#include "usbd_core.h"
#include <string.h>

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_dap_rx_buf[DAP_MAX_PACKET_SIZE];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_dap_tx_buf[DAP_MAX_PACKET_SIZE];

static volatile uint32_t s_rx_pending_len = 0U;
static volatile uint8_t  s_tx_busy        = 0U;
static volatile uint16_t s_packet_size    = DAP_MAX_PACKET_SIZE;

uint8_t *dap_transport_rx_buf(void)
{
    return s_dap_rx_buf;
}

void dap_transport_init(uint16_t packet_size, const char *serial_str)
{
    dap_core_init();
    s_packet_size = (packet_size >= 64U && packet_size <= DAP_MAX_PACKET_SIZE)
                    ? packet_size : DAP_MAX_PACKET_SIZE;
    dap_core_set_packet_size(s_packet_size);
    dap_core_set_serial(serial_str);
    s_rx_pending_len = 0U;
    s_tx_busy = 0U;
}

void dap_transport_reset(void)
{
    dap_core_reset();
    s_rx_pending_len = 0U;
    s_tx_busy = 0U;
}

void dap_transport_on_rx(const uint8_t *data, uint32_t len)
{
    (void)data;
    if (len > DAP_MAX_PACKET_SIZE) len = DAP_MAX_PACKET_SIZE;
    s_rx_pending_len = len;
}

void dap_transport_on_tx_done(void)
{
    s_tx_busy = 0U;
}

void dap_transport_poll(uint8_t busid, uint8_t in_ep, uint8_t out_ep)
{
    uint32_t len = s_rx_pending_len;
    if (len == 0U || s_tx_busy) {
        return;
    }

    uint32_t resp_len = dap_core_execute(s_dap_rx_buf, len, s_dap_tx_buf, s_packet_size);
    s_rx_pending_len = 0U;

    /* Re-arm OUT endpoint immediately before/alongside IN transfer */
    usbd_ep_start_read(busid, out_ep, s_dap_rx_buf, s_packet_size);

    if (resp_len > 0U) {
        s_tx_busy = 1U;
        if (usbd_ep_start_write(busid, in_ep, s_dap_tx_buf, resp_len) < 0) {
            s_tx_busy = 0U;
        }
    }
}
