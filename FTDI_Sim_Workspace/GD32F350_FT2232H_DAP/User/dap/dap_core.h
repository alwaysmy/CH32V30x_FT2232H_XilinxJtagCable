#ifndef _DAP_CORE_H_
#define _DAP_CORE_H_

#include <stdint.h>

/* ============================================================================
 * Layer 2: Platform-Agnostic CMSIS-DAP v2.1 Protocol Engine (dap_core)
 * Zero MCU register dependencies — portable to CH32 / STM32 / GD32 / ESP32.
 * ============================================================================ */

#ifndef DAP_MAX_PACKET_SIZE
#define DAP_MAX_PACKET_SIZE     512U
#endif

void     dap_core_init(void);
void     dap_core_reset(void);
void     dap_core_set_packet_size(uint16_t packet_size);
void     dap_core_set_serial(const char *serial_str);
void     dap_core_set_transfer_abort(void);

/* Process one CMSIS-DAP request packet and write response into `resp`.
 * Returns response length in bytes. */
uint32_t dap_core_execute(const uint8_t *req, uint32_t req_len, uint8_t *resp, uint32_t resp_max);

#endif /* _DAP_CORE_H_ */
