

#ifndef __CDC_UART_H__
#define __CDC_UART_H__

#include "main.h"
#include "usbd_core.h"
#include "usb_dc.h"
#include "usbd_cdc.h"

/* FT2232H Channel B: USART2 (PA2=TX, PA3=RX), DMA1_Ch7(TX) / DMA1_Ch6(RX) */
#define UART_TX_RING_SIZE  1024
#define UART_RX_DMA_SIZE   8192
#define UART_IN_RING_CNT   8

void cdc_uart_init(uint8_t busid, uint8_t intf_num, uint8_t out_ep, uint8_t in_ep);
void cdc_uart_reset(uint8_t busid);
void cdc_uart_out_start(uint8_t busid);
void cdc_uart_configured(uint8_t busid);
void cdc_uart_poll(uint8_t busid);
void cdc_uart_timer_fire(uint8_t busid);
void cdc_uart_set_baudrate(uint32_t baudrate);
void cdc_uart_set_data(uint8_t databits, uint8_t parity, uint8_t stopbits);
void cdc_uart_purge(uint8_t purge_rx, uint8_t purge_tx);

#endif // __CDC_UART_H__

