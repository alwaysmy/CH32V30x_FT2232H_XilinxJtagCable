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
int ftdi_jtag_ctrl_pending(void);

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
#define SIO_JUMP_BOOTLOADER_REQUEST   0x93 /* 触发进入 bootloader */
#define SIO_JUMP_BOOTLOADER_MAGIC     0x5AA5 /* 安全验证值 */
#define SIO_DIAG_REQUEST              0x95 /* 读取调试计数器 */
#define SIO_SYSTEM_RESET_REQUEST      0x94 /* 触发系统复位（不进 bootloader） */

/* XLinkStudio D2XX FT_ReadEE/FT_WriteEE 扩展管理地址（与 CH32 App V2.x 完全一致） */
#define XLINK_EE_INFO_BASE_WORD       0x5A00U
#define XLINK_EE_INFO_WORD_COUNT      8U
#define XLINK_EE_JUMP_BL_WORD         0x5AA5U
#define XLINK_EE_JUMP_BL_VAL          0xB007U
#define XLINK_EE_SYS_RESET_WORD       0x5AA5U
#define XLINK_EE_SYS_RESET_VAL        0x5253U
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
void ftdi_request_bootloader_jump(void);

extern void ftdev_init();

#endif //_USBD_FTDI_H_