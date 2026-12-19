#ifndef _BOARD_CFG_H_
#define _BOARD_CFG_H_

#include "ch32v30x.h"

/* ============================================================================
 * 硬件引脚集中宏定义 (板级改版仅需修改本文件或通过 CMake -D 覆盖)
 * ============================================================================ */

/* 1. 状态指示 LED (默认 PC8, 高电平点亮) */
#ifndef LED_GPIO_RCC
#define LED_GPIO_RCC       RCC_APB2Periph_GPIOC
#define LED_GPIO_PORT      GPIOC
#define LED_GPIO_PIN       GPIO_Pin_8
#define LED_ACTIVE_HIGH    1
#endif

/* 2. 可选 Bootloader 物理按键 (默认 PA8, 低电平触发, 默认编译关闭) */
#ifndef BOOTLOADER_BTN_ENABLE
#define BOOTLOADER_BTN_ENABLE 0
#endif

#ifndef BTN_GPIO_RCC
#define BTN_GPIO_RCC       RCC_APB2Periph_GPIOA
#define BTN_GPIO_PORT      GPIOA
#define BTN_GPIO_PIN       GPIO_Pin_8
#define BTN_EXTI_PORT_SRC  GPIO_PortSourceGPIOA
#define BTN_EXTI_PIN_SRC   GPIO_PinSource8
#define BTN_EXTI_LINE      EXTI_Line8
#define BTN_EXTI_IRQn      EXTI9_5_IRQn
#endif

/* 3. 可选目标板硬件复位 nRST (映射至 MPSSE ADBUS4, 默认 PB0, 编译默认关闭) */
#ifndef TARGET_NRST_ENABLE
#define TARGET_NRST_ENABLE 0
#endif

#ifndef TARGET_NRST_GPIO_RCC
#define TARGET_NRST_GPIO_RCC   RCC_APB2Periph_GPIOB
#define TARGET_NRST_GPIO_PORT  GPIOB
#define TARGET_NRST_GPIO_PIN   GPIO_Pin_0
#define TARGET_NRST_ADBUS_BIT  4U
#endif

/* 4. 可选目标板供电状态监测 VREF_DET (映射至 MPSSE ADBUS7, 默认 PB1, 编译默认关闭) */
#ifndef TARGET_VREF_ENABLE
#define TARGET_VREF_ENABLE 0
#endif

#ifndef TARGET_VREF_GPIO_RCC
#define TARGET_VREF_GPIO_RCC   RCC_APB2Periph_GPIOB
#define TARGET_VREF_GPIO_PORT  GPIOB
#define TARGET_VREF_GPIO_PIN   GPIO_Pin_1
#define TARGET_VREF_ADBUS_BIT  7U
#endif

/* 5. UID 派生唯一序列号开关 (默认开启，避免 Windows 多设备枚举冲突) */
#ifndef FTDI_UID_SERIAL
#define FTDI_UID_SERIAL 1
#endif

/* ============================================================================
 * Bootloader V2.0 共享元数据与防变砖备份寄存器协议
 * ============================================================================ */
#define BL_INFO_ADDR           0x08004FC0U
#define BL_INFO_MAGIC          0x4654424CU /* "FTBL" */

#define BKP_MAGIC_ENTER_BL     0x5AA5U
#define BKP_BOOT_CNT_BASE      0xB000U
#define BKP_UPGRADE_DIRTY      0xD1A7U
#define BKP_UPGRADE_TRIAL      0x7A1AU

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  ver_major;
    uint8_t  ver_minor;
    uint8_t  ver_patch;
    uint8_t  flags;
    uint32_t app_base;
    uint32_t flash_end;
    char     name[16];
} bl_info_t;

#endif /* _BOARD_CFG_H_ */
