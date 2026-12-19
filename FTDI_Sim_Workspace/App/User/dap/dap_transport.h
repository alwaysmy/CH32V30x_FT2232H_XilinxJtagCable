#ifndef _DAP_TRANSPORT_H_
#define _DAP_TRANSPORT_H_

#include <stdint.h>

/* ============================================================================
 * Layer 1: Transport Adapter (USB Bulk WinUSB CMSIS-DAP v2 / future TCP/BLE)
 * ============================================================================ */

void dap_transport_init(uint16_t packet_size, const char *serial_str);
void dap_transport_reset(void);

/* Called from USB EP5 OUT ISR — queues request for main-loop execution */
void dap_transport_on_rx(const uint8_t *data, uint32_t len);

/* Called from USB EP5 IN ISR — marks TX slot free */
void dap_transport_on_tx_done(void);

/* Called from main loop — executes pending CMSIS-DAP command and sends reply */
void dap_transport_poll(uint8_t busid, uint8_t in_ep, uint8_t out_ep);

/* Buffer accessor for USB OUT DMA arming */
uint8_t *dap_transport_rx_buf(void);

#endif /* _DAP_TRANSPORT_H_ */
