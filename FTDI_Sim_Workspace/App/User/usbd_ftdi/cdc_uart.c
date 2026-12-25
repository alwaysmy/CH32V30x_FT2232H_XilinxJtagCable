

#include "main.h"
#include "usbd_ftdi.h"

#if (FTDI_DEV != FT232H)
#include "cdc_uart.h"

/*
 * FT2232H Channel B (UART):
 *   - PMODMASTER (默认): USART2 PA2(TX)/PA3(RX), DMA1_Channel7(TX)/DMA1_Channel6(RX)
 *   - BOARD_A7_CH32V305: UART7  PC2(TX)/PC3(RX), DMA2_Channel8(TX)/DMA2_Channel9(RX)
 * 4 槽 USB IN 环形队列 + ISR 连续续发设计：主循环 cdc_uart_poll() 负责 TX/RX DMA 与装包，
 * cdc_bulk_in_cb() 在 USBHS ISR 中直接续发已就绪槽位，临界区使用可嵌套 IRQ 保存/恢复。
 */
#if defined(BOARD_A7_CH32V305)
#define XLINK_UART             UART7
#define XLINK_UART_RCC_APB1    RCC_APB1Periph_UART7
#define XLINK_UART_GPIO_RCC    RCC_APB2Periph_GPIOC
#define XLINK_UART_GPIO_PORT   GPIOC
#define XLINK_UART_TX_PIN      GPIO_Pin_2
#define XLINK_UART_RX_PIN      GPIO_Pin_3
#define XLINK_UART_DMA_RCC     RCC_AHBPeriph_DMA2
#define XLINK_UART_RX_DMA_CH   DMA2_Channel9
#define XLINK_UART_TX_DMA_CH   DMA2_Channel8
#define XLINK_UART_TX_DMA_DONE()  ((DMA2_EXTEN->INTFR & 0x00000002U) != 0U)
#define XLINK_UART_TX_DMA_CLR()   do { DMA2_EXTEN->INTFCR = 0x0000000FU; } while (0)
#define XLINK_UART_ALL_DMA_CLR()  do { DMA2_EXTEN->INTFCR = 0x000000FFU; } while (0)
#else
#define XLINK_UART             USART2
#define XLINK_UART_RCC_APB1    RCC_APB1Periph_USART2
#define XLINK_UART_GPIO_RCC    RCC_APB2Periph_GPIOA
#define XLINK_UART_GPIO_PORT   GPIOA
#define XLINK_UART_TX_PIN      GPIO_Pin_2
#define XLINK_UART_RX_PIN      GPIO_Pin_3
#define XLINK_UART_DMA_RCC     RCC_AHBPeriph_DMA1
#define XLINK_UART_RX_DMA_CH   DMA1_Channel6
#define XLINK_UART_TX_DMA_CH   DMA1_Channel7
#define XLINK_UART_TX_DMA_DONE()  ((DMA1->INTFR & DMA1_FLAG_TC7) != 0U)
#define XLINK_UART_TX_DMA_CLR()   do { DMA1->INTFCR = DMA1_IT_GL7; } while (0)
#define XLINK_UART_ALL_DMA_CLR()  do { DMA1->INTFCR = DMA1_IT_GL6 | DMA1_IT_GL7; } while (0)
#endif

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t uart_usb_out_buf[USB_PACKET_SIZE];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t uart_usb_in_buf[UART_IN_RING_CNT][USB_PACKET_SIZE];
static uint16_t uin_pkt_len[UART_IN_RING_CNT];
static uint8_t uart_tx_ring[UART_TX_RING_SIZE];
static uint8_t uart_rx_dma_buf[UART_RX_DMA_SIZE];

static uint8_t g_uart_out_ep = 0x04;
static uint8_t g_uart_in_ep  = 0x83;
static struct usbd_interface g_uart_intf;
static struct usbd_endpoint  g_uart_ep_out;
static struct usbd_endpoint  g_uart_ep_in;

/* USB OUT -> UART TX 状态 */
static volatile uint32_t uart_out_len   = 0;
static volatile uint8_t  uart_out_ready = 0;
static volatile uint8_t  uart_out_armed = 0;
static uint16_t utx_rp = 0;
static uint16_t utx_wp = 0;
static uint16_t utx_next_rp = 0;
static uint8_t  utx_dma_busy = 0;

/* UART RX -> USB IN 多槽环形队列状态 (ISR 连续续发, 避免三口并发时等待主循环轮询) */
static uint16_t urx_rp = 0;
static volatile uint8_t uin_rp = 0;
static volatile uint8_t uin_wp = 0;
static uint16_t uin_fill_len = 2;
static volatile uint8_t uin_busy = 0;
static volatile uint32_t uart_reset_gen = 0;

/* 当前串口配置缓存 */
static uint32_t cur_baudrate = 115200;
static uint8_t  cur_databits = 8;
static uint8_t  cur_parity   = 0; /* 0:None, 1:Odd, 2:Even */
static uint8_t  cur_stopbits = 0; /* 0:1bit, 1:1.5bit, 2:2bit */

extern int usbd_ftdi_vendor_handler(uint8_t busid, struct usb_setup_packet *setup, uint8_t **data, uint32_t *len);
extern void ftdi_notify_handler(uint8_t busid, uint8_t event, void *arg);
extern volatile u64 time_ms;

typedef struct {
	u8 bitmode;
	u8 latency_timer;
	u64 timeout;
} FTDEV_REF;
extern FTDEV_REF ftdevs[2];

static void usart2_apply_config(void)
{
	RCC_ClocksTypeDef clocks;
	RCC_GetClocksFreq(&clocks);

	if (XLINK_UART->CTLR1 & USART_CTLR1_UE) {
		uint32_t to = 50000U;
		while (((XLINK_UART->STATR & USART_FLAG_TC) == 0U) && --to) {}
	}
	XLINK_UART->CTLR1 &= (uint16_t)(~USART_CTLR1_UE);

	uint32_t baud = cur_baudrate;
	if (baud < 300U) baud = 300U;
	if (baud > 6000000U) baud = 6000000U;

	uint32_t brr = (clocks.PCLK1_Frequency + (baud / 2U)) / baud;
	if (brr < 16U) brr = 16U;
	XLINK_UART->BRR = (uint16_t)brr;

	uint16_t ctlr1 = USART_Mode_Tx | USART_Mode_Rx;
	if (cur_parity == 1) {
		ctlr1 |= USART_Parity_Odd | ((cur_databits == 7U) ? USART_WordLength_8b : USART_WordLength_9b);
	} else if (cur_parity == 2) {
		ctlr1 |= USART_Parity_Even | ((cur_databits == 7U) ? USART_WordLength_8b : USART_WordLength_9b);
	} else {
		ctlr1 |= USART_Parity_No | USART_WordLength_8b;
	}
	XLINK_UART->CTLR1 = ctlr1;

	uint16_t ctlr2 = USART_StopBits_1;
	if (cur_stopbits == 1) {
		ctlr2 = USART_StopBits_1_5;
	} else if (cur_stopbits == 2) {
		ctlr2 = USART_StopBits_2;
	}
	XLINK_UART->CTLR2 = ctlr2;
	XLINK_UART->CTLR3 = USART_DMAReq_Tx | USART_DMAReq_Rx;

	XLINK_UART->CTLR1 |= USART_CTLR1_UE;
}

static void usart2_hw_init(void)
{
	GPIO_InitTypeDef gpio = {0};

	RCC_APB1PeriphClockCmd(XLINK_UART_RCC_APB1, ENABLE);
	RCC_APB2PeriphClockCmd(XLINK_UART_GPIO_RCC, ENABLE);
	RCC_AHBPeriphClockCmd(XLINK_UART_DMA_RCC, ENABLE);

	gpio.GPIO_Pin   = XLINK_UART_TX_PIN;
	gpio.GPIO_Speed = GPIO_Speed_50MHz;
	gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
	GPIO_Init(XLINK_UART_GPIO_PORT, &gpio);

	gpio.GPIO_Pin   = XLINK_UART_RX_PIN;
	gpio.GPIO_Mode  = GPIO_Mode_IPU;
	GPIO_Init(XLINK_UART_GPIO_PORT, &gpio);

	usart2_apply_config();

	/* 启动 RX 循环 DMA */
	XLINK_UART_RX_DMA_CH->CFGR  = 0;
	XLINK_UART_ALL_DMA_CLR();
	XLINK_UART_RX_DMA_CH->PADDR = (uint32_t)&XLINK_UART->DATAR;
	XLINK_UART_RX_DMA_CH->MADDR = (uint32_t)uart_rx_dma_buf;
	XLINK_UART_RX_DMA_CH->CNTR  = UART_RX_DMA_SIZE;
	XLINK_UART_RX_DMA_CH->CFGR  = DMA_DIR_PeripheralSRC | DMA_MemoryInc_Enable |
	                              DMA_PeripheralDataSize_Byte | DMA_MemoryDataSize_Byte |
	                              DMA_Mode_Circular | DMA_Priority_VeryHigh | 0x0001U;

	XLINK_UART_TX_DMA_CH->CFGR  = 0;
	urx_rp = 0;
	utx_rp = 0;
	utx_wp = 0;
	utx_next_rp = 0;
	utx_dma_busy = 0;
}

static uint8_t uart_line_err = 0; /* 锁存 FTDI Line Status 错误位: OE(0x02)/PE(0x04)/FE(0x08) */

static void uart_in_kick_locked(uint8_t busid)
{
	if (!uin_busy && (uin_rp != uin_wp)) {
		uin_busy = 1;
		if (usbd_ep_start_write(busid, g_uart_in_ep, uart_usb_in_buf[uin_rp], uin_pkt_len[uin_rp]) < 0) {
			uin_busy = 0;
		}
	}
}

static uint8_t uart_in_commit_locked(uint8_t busid, uint8_t allow_empty)
{
	if (!allow_empty && uin_fill_len <= 2U) {
		uart_in_kick_locked(busid);
		return 0;
	}
	/* 定时器触发空包时，若队列已有包在发/待发则无需额外插入空状态包 */
	if (allow_empty && uin_fill_len <= 2U && (uin_busy || (uin_rp != uin_wp))) {
		uart_in_kick_locked(busid);
		return 0;
	}

	uint8_t next_wp = (uint8_t)((uin_wp + 1U) & (UART_IN_RING_CNT - 1U));
	if (next_wp == uin_rp) {
		/* IN 环形队列已满，先尝试踢一次硬件发送 */
		uart_in_kick_locked(busid);
		return 0;
	}

	uint8_t idx = uin_wp;
	uin_pkt_len[idx] = uin_fill_len;
	if (uart_line_err) {
		uart_usb_in_buf[idx][1] |= uart_line_err;
		uart_line_err = 0;
	}
	uin_wp = next_wp;
	*(uint16_t *)&uart_usb_in_buf[uin_wp][0] = STATUS_WORD;
	uin_fill_len = 2;

	uart_in_kick_locked(busid);
	return 1;
}

static uint8_t uart_in_commit(uint8_t busid, uint8_t allow_empty)
{
	usbhs_irq_mask_fast();
	uint8_t ret = uart_in_commit_locked(busid, allow_empty);
	usbhs_irq_unmask_fast();
	return ret;
}

static void cdc_bulk_out_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep;
	uart_out_armed = 0;
	if (nbytes == 0) {
		cdc_uart_out_start(busid);
		return;
	}
	uart_out_len = nbytes;
	uart_out_ready = 1;
}

static void cdc_bulk_in_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep;
	(void)nbytes;
	ftdevs[1].timeout = time_ms + ftdevs[1].latency_timer;
	if (uin_rp != uin_wp) {
		uin_rp = (uint8_t)((uin_rp + 1U) & (UART_IN_RING_CNT - 1U));
	}
	if (uin_rp != uin_wp) {
		if (usbd_ep_start_write(busid, g_uart_in_ep, uart_usb_in_buf[uin_rp], uin_pkt_len[uin_rp]) < 0) {
			uin_busy = 0;
		}
	} else {
		uin_busy = 0;
	}
}

static void cdc_uart_notify_handler(uint8_t busid, uint8_t event, void *arg)
{
	if (event == USBD_EVENT_CLR_HALT) {
		uint8_t ep = (uint8_t)(uintptr_t)arg;
		if (ep == g_uart_in_ep) {
			/* usbd_ep_clear_stall() 已将 TX 端点硬件置回 NAK|DATA0，同步清除 uin_busy 并续发队列 */
			uin_busy = 0;
			uart_in_kick_locked(busid);
		} else if (ep == g_uart_out_ep) {
			/* usbd_ep_clear_stall() 已将 RX 端点恢复为 ACK|DATA0，丢弃未消费旧包并递增 gen 避免覆盖 */
			uart_reset_gen++;
			uart_out_ready = 0;
			uart_out_len = 0;
			uart_out_armed = 0;
			cdc_uart_out_start(busid);
		}
	}
}

void cdc_uart_init(uint8_t busid, uint8_t intf_num, uint8_t out_ep, uint8_t in_ep)
{
	g_uart_out_ep = out_ep;
	g_uart_in_ep  = in_ep;

	g_uart_intf.class_interface_handler = NULL;
	g_uart_intf.class_endpoint_handler  = NULL;
	g_uart_intf.vendor_handler          = usbd_ftdi_vendor_handler;
	g_uart_intf.notify_handler          = cdc_uart_notify_handler;
	g_uart_intf.intf_num                = intf_num;

	g_uart_ep_out.ep_addr = out_ep;
	g_uart_ep_out.ep_cb   = cdc_bulk_out_cb;
	g_uart_ep_in.ep_addr  = in_ep;
	g_uart_ep_in.ep_cb    = cdc_bulk_in_cb;

	usbd_add_interface(busid, &g_uart_intf);
	usbd_add_endpoint(busid, &g_uart_ep_out);
	usbd_add_endpoint(busid, &g_uart_ep_in);

	usart2_hw_init();

	for (uint8_t i = 0; i < UART_IN_RING_CNT; i++) {
		*(uint16_t *)&uart_usb_in_buf[i][0] = STATUS_WORD;
		uin_pkt_len[i] = 2;
	}
	uin_rp = 0;
	uin_wp = 0;
	uin_fill_len = 2;
	uin_busy = 0;
	uart_out_ready = 0;
	uart_out_len = 0;
}

void cdc_uart_reset(uint8_t busid)
{
	(void)busid;
	/* 仅由 USBHS ISR (USBD_EVENT_RESET / USBD_EVENT_CONFIGURED) 调用，无需关开 NVIC */
	uart_reset_gen++;
	XLINK_UART_TX_DMA_CH->CFGR = 0;
	XLINK_UART_TX_DMA_CLR();
	utx_dma_busy = 0;
	utx_rp = 0;
	utx_wp = 0;
	utx_next_rp = 0;
	uart_out_ready = 0;
	uart_out_len = 0;
	uart_out_armed = 0;
	uin_rp = 0;
	uin_wp = 0;
	for (uint8_t i = 0; i < UART_IN_RING_CNT; i++) {
		*(uint16_t *)&uart_usb_in_buf[i][0] = STATUS_WORD;
		uin_pkt_len[i] = 2;
	}
	uin_fill_len = 2;
	uin_busy = 0;
	uart_line_err = 0;

	/* 丢弃未读 RX 残留 */
	urx_rp = (uint16_t)((UART_RX_DMA_SIZE - XLINK_UART_RX_DMA_CH->CNTR) & (UART_RX_DMA_SIZE - 1));
}

void cdc_uart_out_start(uint8_t busid)
{
	if (uart_out_armed || uart_out_ready) {
		return;
	}
	uart_out_armed = 1;
	if (usbd_ep_start_read(busid, g_uart_out_ep, uart_usb_out_buf, g_usb_mps) < 0) {
		uart_out_armed = 0;
	}
}

void cdc_uart_configured(uint8_t busid)
{
	cdc_uart_reset(busid);
	cdc_uart_out_start(busid);
	uart_in_commit_locked(busid, 1);
}

void cdc_uart_purge(uint8_t purge_rx, uint8_t purge_tx)
{
	NVIC_DisableIRQ(USBHS_IRQn);
	if (purge_rx) {
		uart_reset_gen++;
		urx_rp = (uint16_t)((UART_RX_DMA_SIZE - XLINK_UART_RX_DMA_CH->CNTR) & (UART_RX_DMA_SIZE - 1));
		if (uin_busy) {
			/* 保留当前正在 USB DMA 发送中的 uin_rp，丢弃其后排队的旧包 */
			uin_wp = (uint8_t)((uin_rp + 1U) & (UART_IN_RING_CNT - 1U));
		} else {
			uin_wp = uin_rp;
		}
		*(uint16_t *)&uart_usb_in_buf[uin_wp][0] = STATUS_WORD;
		uin_fill_len = 2;
		uart_line_err = 0;
	}
	if (purge_tx) {
		uart_reset_gen++;
		XLINK_UART_TX_DMA_CH->CFGR = 0;
		XLINK_UART_TX_DMA_CLR();
		utx_dma_busy = 0;
		utx_rp = 0;
		utx_wp = 0;
		utx_next_rp = 0;
		uart_out_ready = 0;
		uart_out_len = 0;
		cdc_uart_out_start(0);
	}
	NVIC_EnableIRQ(USBHS_IRQn);
}

void cdc_uart_set_baudrate(uint32_t baudrate)
{
	if (baudrate == 0) return;
	cur_baudrate = baudrate;
	usart2_apply_config();
}

void cdc_uart_set_data(uint8_t databits, uint8_t parity, uint8_t stopbits)
{
	cur_databits = databits;
	cur_parity   = parity;
	cur_stopbits = stopbits;
	usart2_apply_config();
}

void cdc_uart_timer_fire(uint8_t busid)
{
	uart_in_commit(busid, 1);
}

void cdc_uart_poll(uint8_t busid)
{
	uint32_t gen = uart_reset_gen;

	/* 1. 检查 TX DMA 完成且 TXE=1（仅在 DMA 忙时关中断，空闲路径零 PFIC/fence.i 开销） */
	if (utx_dma_busy) {
		usbhs_irq_mask_fast();
		if (uart_reset_gen != gen) {
			usbhs_irq_unmask_fast();
			return;
		}
		if (utx_dma_busy) {
			if (XLINK_UART_TX_DMA_DONE() && (XLINK_UART->STATR & USART_FLAG_TXE)) {
				XLINK_UART_TX_DMA_CH->CFGR = 0;
				XLINK_UART_TX_DMA_CLR();
				utx_rp = utx_next_rp;
				utx_dma_busy = 0;
			}
		}
		usbhs_irq_unmask_fast();
	}

	/* 2. 将 USB OUT 包搬入 UART TX 环形缓冲（空间不足时保持 USB NAK 反压，不丢字节） */
	if (uart_out_ready) {
		uint16_t rp = utx_rp;
		uint16_t wp = utx_wp;
		uint16_t used = (uint16_t)((wp - rp) & (UART_TX_RING_SIZE - 1));
		uint16_t free_space = (uint16_t)((UART_TX_RING_SIZE - 1) - used);
		uint32_t len = uart_out_len;
		if (free_space >= len) {
			uint16_t first = (uint16_t)(UART_TX_RING_SIZE - wp);
			if (first > len) first = (uint16_t)len;
			memcpy(&uart_tx_ring[wp], uart_usb_out_buf, first);
			if (len > first) {
				memcpy(&uart_tx_ring[0], uart_usb_out_buf + first, len - first);
			}
			usbhs_irq_mask_fast();
			if (uart_reset_gen != gen) {
				usbhs_irq_unmask_fast();
				return;
			}
			utx_wp = (uint16_t)((wp + len) & (UART_TX_RING_SIZE - 1));
			uart_out_ready = 0;
			uart_out_len = 0;
			cdc_uart_out_start(busid);
			usbhs_irq_unmask_fast();
		}
	} else if (!uart_out_armed) {
		usbhs_irq_mask_fast();
		if (uart_reset_gen == gen) {
			cdc_uart_out_start(busid);
		}
		usbhs_irq_unmask_fast();
	}

	/* 3. 启动下一段 UART TX DMA（仅在有待发数据且 DMA 空闲时关中断，防止 Bus Reset 竞态） */
	if (!utx_dma_busy && (utx_rp != utx_wp)) {
		usbhs_irq_mask_fast();
		if (uart_reset_gen != gen) {
			usbhs_irq_unmask_fast();
			return;
		}
		if (!utx_dma_busy && (utx_rp != utx_wp)) {
			uint16_t contig = (utx_wp > utx_rp) ? (utx_wp - utx_rp) : (UART_TX_RING_SIZE - utx_rp);
			if (contig > 512U) contig = 512U;
			utx_next_rp = (uint16_t)((utx_rp + contig) & (UART_TX_RING_SIZE - 1));

			XLINK_UART_TX_DMA_CH->CFGR = 0;
			XLINK_UART_TX_DMA_CLR();
			XLINK_UART->STATR &= (uint16_t)(~USART_FLAG_TC);
			XLINK_UART_TX_DMA_CH->PADDR = (uint32_t)&XLINK_UART->DATAR;
			XLINK_UART_TX_DMA_CH->MADDR = (uint32_t)&uart_tx_ring[utx_rp];
			XLINK_UART_TX_DMA_CH->CNTR  = contig;
			XLINK_UART_TX_DMA_CH->CFGR  = DMA_DIR_PeripheralDST | DMA_MemoryInc_Enable |
			                              DMA_PeripheralDataSize_Byte | DMA_MemoryDataSize_Byte |
			                              DMA_Priority_Medium | 0x0001U;
			utx_dma_busy = 1;
		}
		usbhs_irq_unmask_fast();
	}

	/* 4. 采样 UART 硬件错误标志 (ORE/FE/PE/NE) 并映射到 FTDI Line Status 字节 */
	uint16_t st = XLINK_UART->STATR;
	if (st & (USART_FLAG_ORE | USART_FLAG_NE | USART_FLAG_FE | USART_FLAG_PE)) {
		if (st & USART_FLAG_ORE) uart_line_err |= 0x02U; /* FTDI OE */
		if (st & USART_FLAG_PE)  uart_line_err |= 0x04U; /* FTDI PE */
		if (st & USART_FLAG_FE)  uart_line_err |= 0x08U; /* FTDI FE */
	}

	/* 5. 轮询 UART RX 循环 DMA，将新数据批量装入多槽 USB IN 环形队列（ISR 连续续发） */
	uint16_t mps = g_usb_mps;
	uint16_t dma_wp = (uint16_t)((UART_RX_DMA_SIZE - XLINK_UART_RX_DMA_CH->CNTR) & (UART_RX_DMA_SIZE - 1));
	while (urx_rp != dma_wp) {
		uint16_t rx_off = urx_rp;
		uint16_t fill_off = uin_fill_len;
		uint8_t slot = uin_wp;
		if (uart_reset_gen != gen) {
			return;
		}
		uint16_t avail = (dma_wp > rx_off) ? (dma_wp - rx_off) : (UART_RX_DMA_SIZE - rx_off);
		uint16_t space = (uint16_t)(mps - fill_off);
		if (space == 0) {
			if (uart_in_commit(busid, 0)) {
				fill_off = uin_fill_len;
				slot = uin_wp;
				if (uart_reset_gen != gen) {
					return;
				}
				space = (uint16_t)(mps - fill_off);
			} else {
				uint16_t rx_used = (uint16_t)((dma_wp - rx_off) & (UART_RX_DMA_SIZE - 1));
				if (rx_used >= (UART_RX_DMA_SIZE - 16U)) {
					uart_line_err |= 0x02U; /* 环形缓冲高水位反压溢出告警 (FTDI OE) */
				}
				break;
			}
		}
		uint16_t take = (avail < space) ? avail : space;
		memcpy(&uart_usb_in_buf[slot][fill_off], &uart_rx_dma_buf[rx_off], take);

		usbhs_irq_mask_fast();
		if (uart_reset_gen != gen) {
			usbhs_irq_unmask_fast();
			return;
		}
		uin_fill_len = (uint16_t)(fill_off + take);
		urx_rp = (uint16_t)((rx_off + take) & (UART_RX_DMA_SIZE - 1));
		usbhs_irq_unmask_fast();

		if (uin_fill_len >= mps) {
			uart_in_commit(busid, 0);
		}
	}

	if (uart_reset_gen != gen) {
		return;
	}
	if (uin_fill_len >= mps) {
		uart_in_commit(busid, 0);
	} else if (uin_rp != uin_wp) {
		usbhs_irq_mask_fast();
		uart_in_kick_locked(busid);
		usbhs_irq_unmask_fast();
	}
}

#endif // FTDI_DEV != FT232H

