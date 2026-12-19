/*********************************************************************************
 * File Name          : iap.h
 * Author             : 
 * Version            : V1.0.1
 * Date               : 2025/01/09
 * Description        : IAP
*******************************************************************************/
#ifndef __IAP_H
#define __IAP_H

#include "ch32v30x.h"
#include "stdio.h"
#include "ch32v30x_usbfs_device.h"
#include "ch32v30x_usbhs_device.h"
#define PRINT     0

/* 可配置板级 IO 宏（默认与 App 保持一致） */
#ifndef BOOTLOADER_BTN_ENABLE
#define BOOTLOADER_BTN_ENABLE 0
#endif

#ifndef BTN_GPIO_RCC
#define BTN_GPIO_RCC  RCC_APB2Periph_GPIOA
#define BTN_GPIOPORT  GPIOA
#define BTN_GPIO_PIN  GPIO_Pin_8
#endif

#ifndef LED_GPIO_RCC
#define LED_GPIO_RCC  RCC_APB2Periph_GPIOC
#define LED_GPIOPORT  GPIOC
#define LED_GPIO_PIN  GPIO_Pin_8
#define LED_ACTIVE_HIGH 1
#endif

#define USBD_DATA_SIZE         64
#define USER_FLASH_Base        0x08005000U
#define USER_FLASH_END         0x08040000U /* 256 KB 保守边界，兼容全系列 CH32V305/307 */
#define BL_INFO_ADDR           0x08004FC0U

/* Bootloader V2.0 防变砖备份寄存器协议 (BKP_DR1 / BKP_DR2) */
#define BKP_MAGIC_ENTER_BL     0x5AA5U /* App 主动请求一次性进入 Bootloader */
#define BKP_BOOT_CNT_BASE      0xB000U /* 连续启动失败计数基底 (0xB001..0xB003) */
#define BKP_BOOT_CNT_MAX       3U      /* 连续 3 次未确认则自动停留在 Bootloader */
#define BKP_UPGRADE_DIRTY      0xD1A7U /* 正在擦写或试启动失败，禁止跳入半残 App */
#define BKP_UPGRADE_TRIAL      0x7A1AU /* 刷写完成，允许一次性试启动 */

#define BL_INFO_MAGIC          0x4654424CU /* "FTBL" */
#define BL_VER_MAJOR           2U
#define BL_VER_MINOR           1U
#define BL_VER_PATCH           0U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  ver_major;
    uint8_t  ver_minor;
    uint8_t  ver_patch;
    uint8_t  flags;        /* bit0: BTN_ENABLE */
    uint32_t app_base;
    uint32_t flash_end;
    char     name[16];     /* "FTLINK-BL\0..." */
} bl_info_t;

#define Uart_Sync_Head1   0xaa
#define Uart_Sync_Head2   0x55

#define CMD_IAP_PROM      0x80
#define CMD_IAP_ERASE     0x81
#define CMD_IAP_VERIFY    0x82
#define CMD_IAP_END       0x83
#define CMD_JUMP_IAP      0x84
#define CMD_IAP_INFO      0x85

#define ERR_SUCCESS       0x00
#define ERR_ERROR         0x01
#define ERR_End           0x02
#define ERR_INFO          0x03

typedef union __attribute__ ((aligned(4)))_ISP_CMD {

struct{

    u8 Cmd;
    u8 Len;
    u8 data[64];
}UART;

struct{
    u8 Cmd;
    u8 Len;
    u8 data[62];
}program;

struct{
    u8 Cmd;
    u8 Len;
    u8 addr[4];
    u8 data[56];
}verify;

struct{
    u8 buf[64+4];
}other;

} isp_cmd;

typedef void (*iapfun)(void);

extern u8 EP2_Rx_Buffer[USBD_DATA_SIZE+4];
extern const bl_info_t g_bl_info;

u8 RecData_Deal(void);
void GPIO_Cfg_init(void);
u8 BTN_Check(void);
void BL_LED_Set(u8 on);
void BL_BKP_Write(uint16_t reg, uint16_t val);
uint16_t BL_BKP_Read(uint16_t reg);

void USART3_CFG(u32 baudrate);

void UART_Rx_Deal(void);

#endif
