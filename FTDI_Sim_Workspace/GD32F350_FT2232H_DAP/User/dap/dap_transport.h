#ifndef _DAP_TRANSPORT_H_
#define _DAP_TRANSPORT_H_

#include <stdint.h>

/* ============================================================================
 * Layer 1: Transport Adapter (USB Bulk WinUSB CMSIS-DAP v2 / future TCP/BLE)
 * ============================================================================ */

void dap_transport_init(uint16_t packet_size, const char *serial_str);
void dap_transport_start_rx(uint8_t busid, uint8_t out_ep);
void dap_transport_reset(void);
void dap_transport_on_set_interface(void);
void dap_transport_on_clr_halt(uint8_t ep);

/* Called from USB EP5 OUT ISR — queues request and immediately arms next RX slot */
void dap_transport_on_rx_isr(uint8_t busid, uint8_t out_ep, uint32_t len);

/* Called from USB EP5 IN ISR — frees TX slot and immediately kicks next queued reply */
void dap_transport_on_tx_done_isr(uint8_t busid, uint8_t in_ep);

/* Called from main loop — executes pending CMSIS-DAP command and queues reply */
void dap_transport_poll(uint8_t busid, uint8_t in_ep, uint8_t out_ep);

#endif /* _DAP_TRANSPORT_H_ */
