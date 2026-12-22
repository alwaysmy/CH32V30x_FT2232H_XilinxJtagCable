#ifndef GD32_BL_IAP_H
#define GD32_BL_IAP_H

#include <stdint.h>
#include "gd32f3x0.h"

/* Flash layout: 20 KB Bootloader (0x08000000..0x08004FFF) + 44 KB App (0x08005000..0x0800FFFF)
 * 100% compatible with CH32V30x Bootloader V2.1.1 & XLinkStudio */
#define USER_FLASH_BASE         0x08005000U
#define USER_FLASH_END          0x08010000U
#define GD32_FLASH_PAGE_SIZE    1024U
#define BL_INFO_ADDR            0x08004FC0U

/* GD32F350G8 8 KB SRAM bounds for Cortex-M4 MSP validation */
#define GD32_SRAM_BASE          0x20000000U
#define GD32_SRAM_END           0x20002000U

/* Anti-brick Backup Register Protocol (RTC_BKP0 = BKP_DR1, RTC_BKP1 = BKP_DR2) */
#define BKP_MAGIC_ENTER_BL      0x5AA5U /* App soft-trigger: one-shot enter Bootloader */
#define BKP_BOOT_CNT_BASE       0xB000U /* Consecutive crash counter base (0xB001..0xB003) */
#define BKP_BOOT_CNT_MAX        3U      /* 3 unconfirmed boots -> stay in Bootloader */
#define BKP_UPGRADE_DIRTY       0xD1A7U /* Erasing/writing or failed trial -> stay in BL */
#define BKP_UPGRADE_TRIAL       0x7A1AU /* Flash complete -> allow one-shot trial boot */

/* Bootloader V2.1.1 Metadata */
#define BL_INFO_MAGIC           0x4654424CU /* "FTBL" */
#define BL_VER_MAJOR            2U
#define BL_VER_MINOR            1U
#define BL_VER_PATCH            1U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  ver_major;
    uint8_t  ver_minor;
    uint8_t  ver_patch;
    uint8_t  flags;        /* bit0: BTN_ENABLE (0 on GD32F350) */
    uint32_t app_base;
    uint32_t flash_end;
    char     name[16];     /* "XLINK-GD32-BL" */
} bl_info_t;

/* WinUSB IAP Wire Protocol (identical to CH32 Bootloader V2.1.1) */
#define USBD_IAP_PACKET_SIZE    64U
#define CMD_IAP_PROM            0x80U
#define CMD_IAP_ERASE           0x81U
#define CMD_IAP_VERIFY          0x82U
#define CMD_IAP_END             0x83U
#define CMD_JUMP_IAP            0x84U
#define CMD_IAP_INFO            0x85U

#define ERR_SUCCESS             0x00U
#define ERR_ERROR               0x01U
#define ERR_END                 0x02U
#define ERR_INFO                0x03U

extern const bl_info_t g_bl_info;
extern volatile uint8_t g_iap_end_flag;

void     bl_fwdgt_reload(void);
uint16_t bl_bkp_read_dr1(void);
uint16_t bl_bkp_read_dr2(void);
void     bl_bkp_write_dr1(uint16_t val);
void     bl_bkp_write_dr2(uint16_t val);

void     bl_iap_reset_state(void);
uint8_t  bl_iap_process(const uint8_t *rx, uint32_t rx_len, uint8_t *tx, uint32_t *tx_len);

void     bl_usb_init(void);
void     bl_usb_deinit(void);
void     bl_usb_poll(void);

#endif /* GD32_BL_IAP_H */
