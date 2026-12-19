#ifndef _DAP_PHY_H_
#define _DAP_PHY_H_

#include <stdint.h>

/* ============================================================================
 * Layer 3: Hardware-Agnostic SWD Wire PHY Interface (dap_phy)
 * Porting to STM32 / GD32 / ESP32 only requires implementing these functions.
 * ============================================================================ */

/* CMSIS-DAP SWJ Pin bitmasks */
#define DAP_SWJ_SWCLK_TCK       (1U << 0)
#define DAP_SWJ_SWDIO_TMS       (1U << 1)
#define DAP_SWJ_TDI             (1U << 2)
#define DAP_SWJ_TDO             (1U << 3)
#define DAP_SWJ_nTRST           (1U << 5)
#define DAP_SWJ_nRESET          (1U << 7)

/* SWD ACK values */
#define SWD_ACK_OK              0x01U
#define SWD_ACK_WAIT            0x02U
#define SWD_ACK_FAULT           0x04U
#define SWD_ACK_NO_ACK          0x07U

/* SWD Transfer Request bits (same as CMSIS-DAP DAP_TRANSFER_*) */
#define DAP_TRANSFER_APnDP      (1U << 0)
#define DAP_TRANSFER_RnW        (1U << 1)
#define DAP_TRANSFER_A2         (1U << 2)
#define DAP_TRANSFER_A3         (1U << 3)
#define DAP_TRANSFER_MATCH_VALUE (1U << 4)
#define DAP_TRANSFER_MATCH_MASK  (1U << 5)

void     dap_phy_init(void);
void     dap_phy_deinit(void);
void     dap_phy_set_clock(uint32_t clock_hz);
void     dap_phy_swd_configure(uint8_t turnaround, uint8_t data_phase);
void     dap_phy_set_idle_cycles(uint8_t idle_cycles);
void     dap_phy_delay_us(uint32_t us);

uint8_t  dap_phy_swj_pins(uint8_t pin_out, uint8_t pin_sel, uint32_t wait_us);
void     dap_phy_swj_sequence(uint32_t bit_count, const uint8_t *data);
void     dap_phy_swd_sequence_out(uint32_t bit_count, const uint8_t *data);
void     dap_phy_swd_sequence_in(uint32_t bit_count, uint8_t *data);

/* Execute a single SWD transaction (request byte + 32-bit data pointer).
 * Returns SWD_ACK_OK / SWD_ACK_WAIT / SWD_ACK_FAULT / SWD_ACK_NO_ACK | 0x08 (parity error). */
uint8_t  dap_phy_swd_transfer(uint8_t request, uint32_t *data);

/* Block read/write helpers for DAP_TransferBlock (little-endian byte buffers). */
uint8_t  dap_phy_swd_read_block(uint8_t request, uint8_t *dst_le, uint16_t count,
                                uint8_t is_ap, uint16_t retry_limit,
                                volatile uint8_t *abort_flag, uint16_t *done_count);
uint8_t  dap_phy_swd_write_block(uint8_t request, const uint8_t *src_le, uint16_t count,
                                 uint16_t retry_limit, volatile uint8_t *abort_flag,
                                 uint16_t *done_count);

#endif /* _DAP_PHY_H_ */
