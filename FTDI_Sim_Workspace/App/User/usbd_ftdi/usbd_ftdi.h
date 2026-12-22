#ifndef _USBD_FTDI_H_
#define _USBD_FTDI_H_

#include "main.h"
#include "usb_config.h"
#include "ftdi_dev_cfg.h"


#define DEFAULT_FTDI_LATENCY_TIMER 16 //固定设计16ms超时
/*************************************************************************************/
#define USBD_VID           0x0403
#define USBD_MAX_POWER     100

#ifdef CONFIG_USB_HS
#define USB_PACKET_SIZE 512
#else
#define USB_PACKET_SIZE 64
#endif
#define USB_HS_PACKET_SIZE 512
#define USB_FS_PACKET_SIZE 64

extern volatile uint16_t g_usb_mps;
extern uint8_t jtag_resp_buf[2][1024];
extern volatile uint8_t jtag_fill_idx;
extern volatile int jtag_resp_size;
int ftdi_jtag_ctrl_pending(void);
void jtag_write(uint8_t byte);
void jtag_write_bulk(const uint8_t *src, int len);

/* 直接写 PFIC->IRER/IENR 屏蔽 USBHS 中断，避免 NVIC_DisableIRQ 内置 fence.i 冲刷 I-Cache */
static inline void usbhs_irq_mask_fast(void)
{
    PFIC->IRER[(uint32_t)USBHS_IRQn >> 5] = (1U << ((uint32_t)USBHS_IRQn & 0x1FU));
    __asm volatile ("" ::: "memory");
}

static inline void usbhs_irq_unmask_fast(void)
{
    __asm volatile ("" ::: "memory");
    PFIC->IENR[(uint32_t)USBHS_IRQn >> 5] = (1U << ((uint32_t)USBHS_IRQn & 0x1FU));
}

/* 热路径内联 1B / 4B 响应回写：不跨包边界且未满时零函数调用直接落盘 */
static inline void jtag_write_fast(uint8_t byte)
{
    int sz = jtag_resp_size;
    uint32_t mps = g_usb_mps;
    uint32_t off = (uint32_t)sz & (mps - 1U);
    if (off != 0U && (sz + 1) < (int)(mps * 2U)) {
        jtag_resp_buf[jtag_fill_idx][sz] = byte;
        jtag_resp_size = sz + 1;
        return;
    }
    jtag_write(byte);
}

static inline void jtag_write_bulk4_fast(const uint8_t *src)
{
    int sz = jtag_resp_size;
    uint32_t mps = g_usb_mps;
    uint32_t off = (uint32_t)sz & (mps - 1U);
    if (off != 0U && (off + 4U) <= mps && (sz + 4) < (int)(mps * 2U)) {
        uint8_t *dst = &jtag_resp_buf[jtag_fill_idx][sz];
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
        jtag_resp_size = sz + 4;
        return;
    }
    jtag_write_bulk(src, 4);
}

/******************************************/
#define FT2232H_PID 0x6010
#define FT4232H_PID 0x6011
#define FT232H_PID 0x6014
/* bcd devices,必须对应准确的型号，否则PC驱动操作不一致，读eeprom会卡住*/
#define FT232B_BCDD 0x400
#define FT2232D_BCDD 0x0500  // 0x400也显示2232D //2232C？
#define FT232R_BCDD 0x0600
#define FT2232H_BCDD 0x0700
#define FT4232H_BCDD 0x0800
#define FT232H_BCDD 0x0900
/******************************************************************************/

/* FTDI vendor Requests */

/*
 * BmRequestType:  0100 0000B
 * bRequest:       SIO_RESET_REQUEST
 * wValue:         Control Value
 *                   0 = Reset SIO
 *                   1 = Purge RX buffer
 *                   2 = Purge TX buffer
 * wIndex:         Port
 * wLength:        0
 * Data:           None
 *
 * The Reset SIO command has this effect:
 *
 *    Sets flow control set to 'none'
 *    Event char = $0D
 *    Event trigger = disabled
 *    Purge RX buffer
 *    Purge TX buffer
 *    Clear DTR
 *    Clear RTS
 *    baud and data format not reset
 *
 * The Purge RX and TX buffer commands affect nothing except the buffers
 *
   */
/* FTDI_SIO_MODEM_CTRL */
/*
 * BmRequestType:   0100 0000B
 * bRequest:        FTDI_SIO_MODEM_CTRL
 * wValue:          ControlValue (see below)
 * wIndex:          Port
 * wLength:         0
 * Data:            None
 *
 * NOTE: If the device is in RTS/CTS flow control, the RTS set by this
 * command will be IGNORED without an error being returned
 * Also - you can not set DTR and RTS with one control message
 */
#define SIO_RESET_REQUEST             0x00 /* Reset the port */
#define SIO_SET_MODEM_CTRL_REQUEST    0x01 /* Set the modem control register */
#define SIO_SET_FLOW_CTRL_REQUEST     0x02 /* Set flow control register */
#define SIO_SET_BAUDRATE_REQUEST      0x03 /* Set baud rate */
#define SIO_SET_DATA_REQUEST          0x04 /* Set the data characteristics of the port */
#define SIO_POLL_MODEM_STATUS_REQUEST 0x05
#define SIO_SET_EVENT_CHAR_REQUEST    0x06
#define SIO_SET_ERROR_CHAR_REQUEST    0x07
#define SIO_SET_LATENCY_TIMER_REQUEST 0x09
#define SIO_GET_LATENCY_TIMER_REQUEST 0x0A
#define SIO_SET_BITMODE_REQUEST       0x0B /* 切换BITMODE,目前制作了退出TODO: */
#define SIO_READ_PINS_REQUEST         0x0C
#define SIO_READ_EEPROM_REQUEST       0x90 /* 读出请求，已有 */
#define SIO_WRITE_EEPROM_REQUEST      0x91 /* 写入请求，不实现 */
#define SIO_ERASE_EEPROM_REQUEST      0x92 /* 擦除请求，不实现 */

/* 历史私有 EP0 请求 0x93/0x94/0x95 开关：
 * 默认关闭 (0)——本机 ftdibus.sys v2.12.36.20 静态分析证实 bRequest=0x93 (0x14000b936)
 * 与 0x95 (0x14000bb0c) 已被 FTDI 官方驱动内部占用，且 D2XX 驱动不允许调用方自由指定 bRequest。 */
#ifndef FTDI_ENABLE_LEGACY_EP0_93_95
#define FTDI_ENABLE_LEGACY_EP0_93_95  0
#endif

/* 历史 MPSSE 带内 0xF0 管理指令开关：
 * 默认关闭 (0)——严格按 FTDI AN_108 §3.1，未知高位指令应立即回 0xFA <op> 而不吞后续字节，
 * 且带内通道依赖先切入 MPSSE 模式；现已迁移至 D2XX 官方公开 API FT_ReadEE/FT_WriteEE 超越界地址通道。 */
#ifndef FTDI_ENABLE_MPSSE_CUSTOM_F0
#define FTDI_ENABLE_MPSSE_CUSTOM_F0   0
#endif

/* D2XX 官方公开 API FT_ReadEE (0x90) / FT_WriteEE (0x91) EEPROM 超越界扩展通道开关：
 * 默认开启 (1)——经 A7_CH32V305 实机 + ftd2xx.dll v3.2.21.1 / ftdibus.sys v2.12.36.20 实测验证：
 *   - 真实 FT2232H/FT232H EEPROM 仅占 0x0000..0x007F (128 words)，ftdibus.sys 将 16-bit wIndex 原样透传；
 *   - 公开标准 API、全芯片型号/全平台通用、纯 EP0 控制传输，不切换/不打断 MPSSE/JTAG/UART 数据通路。 */
#ifndef FTDI_ENABLE_EEPROM_EXT_CMD
#define FTDI_ENABLE_EEPROM_EXT_CMD    1
#endif

#define XLINK_EE_INFO_BASE_WORD       0x5A00U /* FT_ReadEE(0x5A00..0x5A07) -> 8 words = 16B 版本帧 */
#define XLINK_EE_INFO_WORD_COUNT      8U
#define XLINK_EE_JUMP_BL_WORD         0x5AA5U /* FT_WriteEE(0x5AA5, 0xB007) -> 进 Bootloader */
#define XLINK_EE_JUMP_BL_VAL          0xB007U
#define XLINK_EE_SYS_RESET_WORD       0x5AA4U /* FT_WriteEE(0x5AA4, 0x5253) -> 软复位 */
#define XLINK_EE_SYS_RESET_VAL        0x5253U

/* D2XX 未文档化 VendorCmd EP0 通道开关 (ftd2xx.dll: FT_VendorCmdGet/Set[Ex])：
 * 默认关闭 (0)——经实机测试 + ftdibus.sys v2.12.36.20 入口反汇编 (0x14000bce2..0x14000bd45) 证实：
 *   驱动在 IOCTL 入口硬编码校验 bcdDevice & 0xFF00 白名单 (0x1000/0x1400..0x1600/0x1800/0x1900/0x2100/0x2700)，
 *   对 FT2232H (0x0700) 与 FT232H (0x0900) 直接在内核返回 STATUS_UNSUCCESSFUL (FT_IO_ERROR=4)，不发 USB 包。 */
#ifndef FTDI_ENABLE_VENDOR_CMD_20_23
#define FTDI_ENABLE_VENDOR_CMD_20_23  0
#endif

#define SIO_VENDOR_CMD_GET_REQUEST    0x20 /* FT_VendorCmdGet   (IN)  */
#define SIO_VENDOR_CMD_SET_REQUEST    0x21 /* FT_VendorCmdSet   (OUT) */
#define SIO_VENDOR_CMD_GETEX_REQUEST  0x22 /* FT_VendorCmdGetEx (IN)  */
#define SIO_VENDOR_CMD_SETEX_REQUEST  0x23 /* FT_VendorCmdSetEx (OUT) */

/* XLink 免驱 EP0 管理子命令 (经 FT_VendorCmdGetEx 0x22 / FT_VendorCmdSet[Ex] 0x21/0x23 承载) */
#define XLINK_VCMD_GET_INFO_WVAL      0x5A1FU /* FT_VendorCmdGetEx(h, 0x5A1F, buf, 16) -> 16B 版本帧 */
#define XLINK_VCMD_JUMP_BL_WVAL       0x5AA5U /* FT_VendorCmdSetEx(h, 0x5AA5, {5A,A5,B0,07}, 4) -> 进 BL */
#define XLINK_VCMD_SYS_RESET_WVAL     0x5AA4U /* FT_VendorCmdSetEx(h, 0x5AA4, {5A,A5,52,53}, 4) -> 软复位 */
#define XLINK_VCMD_SET_REQ_BYTE       0xA5U   /* FT_VendorCmdSet(h, 0xA5, {5A,A5,B0,07}, 4) 兼容入口 */

#define SIO_JUMP_BOOTLOADER_REQUEST   0x93 /* [已停用，受 FTDI_ENABLE_LEGACY_EP0_93_95 控制] */
#define SIO_JUMP_BOOTLOADER_MAGIC     0x5AA5 /* 安全验证值 */
#define SIO_DIAG_REQUEST              0x95 /* [已停用，受 FTDI_ENABLE_LEGACY_EP0_93_95 控制] */
#define SIO_SYSTEM_RESET_REQUEST      0x94 /* [已停用，受 FTDI_ENABLE_LEGACY_EP0_93_95 控制] */
/******************************************************************************/

/* FTDI_SIO_RESET */
#define FTDI_SIO_RESET_SIO 0
#define FTDI_SIO_RESET_PURGE_RX 1
#define FTDI_SIO_RESET_PURGE_TX 2

// 这部分的功能可参考ftdi_sio.h 内的说明和定义
/*
 * BmRequestType:  0100 0000B
 * bRequest:       FTDI_SIO_RESET
 * wValue:         Control Value
 *                   0 = Reset SIO
 *                   1 = Purge RX buffer
 *                   2 = Purge TX buffer
 * wIndex:         Port
 * wLength:        0
 * Data:           None
 *
 * The Reset SIO command has this effect:
 *
 *    Sets flow control set to 'none'
 *    Event char = $0D
 *    Event trigger = disabled
 *    Purge RX buffer
 *    Purge TX buffer
 *    Clear DTR
 *    Clear RTS
 *    baud and data format not reset
 *
 * The Purge RX and TX buffer commands affect nothing except the buffers
 *
   */

//TODO: 注意到FT232和FT2232插入的分段字符不一致，FT232的为32 60，FT2232的没有验证，原设计为02 60，虽然目前无论哪个都不影响使用，但是这里还是区分出来
// 这个字端实际上应该是状态字，理论上来说不会是一样的，但是这里就先按照正常的固定值来写,在Wireshark中有更详细的说明，见文档记录，有一个比特和USBFS HS包大小有关；//TODO:后期移植到FS上这里可能需要修改。
#define RESP_BUF0 0x32
#define RESP_BUF1 0x60
#define STATUS_WORD 0x6032 //注意大小端

extern uint16_t ftdi_eeprom_info[];
void ftdi_eeprom_init(const char *sn6);
uint32_t ftdi_uid_hash32(void);
void ftdi_fill_version_info(uint8_t resp[16]);
void ftdi_request_bootloader_jump(void);

extern void ftdev_init();

#endif //_USBD_FTDI_H_