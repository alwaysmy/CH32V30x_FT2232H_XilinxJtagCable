#ifndef _BOARD_CFG_H_
#define _BOARD_CFG_H_

#ifdef BOARD_GD32F350G8
#include "gd32f3x0.h"
#ifdef BIT
#undef BIT
#endif
#include <stdint.h>

#define USB_IRQ_NUM            USBFS_IRQn

#ifndef LED_STATUS_ENABLE
#define LED_STATUS_ENABLE      1
#endif
#define LED_GPIO_RCU           RCU_GPIOB
#define LED_GPIO_PORT          GPIOB
#define LED_GPIO_PIN           GPIO_PIN_0
#define LED_ACTIVE_HIGH        1

#ifndef BOOTLOADER_BTN_ENABLE
#define BOOTLOADER_BTN_ENABLE  0
#endif

#ifndef TARGET_NRST_ENABLE
#define TARGET_NRST_ENABLE     0
#endif
#ifndef TARGET_VREF_ENABLE
#define TARGET_VREF_ENABLE     0
#endif
#ifndef FTDI_UID_SERIAL
#define FTDI_UID_SERIAL        1
#endif

/* GD32F350 USBFS 1.25 KB 单口 FIFO SRAM 存在 SIE 级 IN/OUT 并发访问冒险
 * (已在 GD32F350_CherryUSBCDC 实证)；SWD 零延迟快路径达 ~350-400 KiB/s 时，
 * 若 DAP_PACKET_COUNT > 1 会触发高频全双工 IN+OUT 重叠导致偶发丢包/错序。
 * 默认设为 1 强制严格半双工 (1-in-flight)，零丢包且仍可发挥 SWD 快路径绝大部分提速。 */
#ifndef DAP_PACKET_COUNT
#define DAP_PACKET_COUNT       1U
#endif

/* GD32F350 系统主频配置 (MHz) — 可直接在此修改，也支持 CMake `-DGD32_SYSCLK_MHZ=...` 覆盖:
 *   96  : 官方规格     (HXTAL 8M x12, USBFS=PLL/2   = 48MHz, SPI0 最高 24.0 MHz)
 *   120 : 默认甜点主频 (HXTAL 8M x15, USBFS=PLL/2.5 = 48MHz, SPI0 精确 30.0 MHz)
 *   144 : 中度超频     (HXTAL 8M x18, USBFS=PLL/3   = 48MHz, SPI0 18.0/36.0 MHz)
 *   168 : 高频超频     (HXTAL 8M x21, USBFS=PLL/3.5 = 48MHz, SPI0 21.0/42.0 MHz)
 */
#ifndef GD32_SYSCLK_MHZ
#define GD32_SYSCLK_MHZ        120U
#endif

/* Unified GD32F350G8 QFN28-safe pinout:
 * - MPSSE JTAG (SPI0 AF0): PA4=TMS, PA5=TCK, PA6=TDO, PA7=TDI, PA1=ADBUS4(JTAG_nRST)
 * - Independent SWD:       PB6=SWCLK, PB7=SWDIO, PB5=SWD_nRST, PA0=nTRST
 * - LED:                   PB0 (active high)
 * - USBFS:                 PA11/PA12
 */
#ifndef XLINK_USB_MANUF_STR
#define XLINK_USB_MANUF_STR    "Xilinx"
#endif
#ifndef XLINK_USB_PROD_STR
#define XLINK_USB_PROD_STR     "XLink GD32 JTAG"
#endif
#ifndef XLINK_USB_UART_STR
#define XLINK_USB_UART_STR     "XLink Port B"
#endif
#ifndef XLINK_USB_DAP_STR
#define XLINK_USB_DAP_STR      "XLink GD32 CMSIS-DAP v2"
#endif
#ifndef XLINK_DAP_VENDOR_STR
#define XLINK_DAP_VENDOR_STR   "XLink"
#endif
#ifndef XLINK_DAP_PRODUCT_STR
#define XLINK_DAP_PRODUCT_STR  "XLink GD32 CMSIS-DAP v2"
#endif
#ifndef XLINK_USB_SN_PREFIX
#define XLINK_USB_SN_PREFIX    "GD"
#endif

#else /* !BOARD_GD32F350G8 (CH32V30x) */

#include "ch32v30x.h"
#define USB_IRQ_NUM            USBHS_IRQn

/* ============================================================================
 * 硬件引脚集中宏定义 (板级改版仅需修改本文件或通过 CMake -D 覆盖)
 * ============================================================================ */

/* 1. 状态指示 LED (默认开启, PC8, 高电平点亮) */
#ifndef LED_STATUS_ENABLE
#define LED_STATUS_ENABLE  1
#endif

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
 * 6. FT2232H Channel A 完整 12 路扩展 MPSSE GPIO (ADBUS4~7 + ACBUS0~7)
 *    - 默认全部关闭 (未启用引脚自动回退影子寄存器 + Vivado 兼容掩码)
 *    - 可通过 FTLinkStudio 引脚配置器一键生成本文件，或手动修改宏开关
 * ============================================================================ */
#ifndef MPSSE_ADBUS4_ENABLE
#define MPSSE_ADBUS4_ENABLE     TARGET_NRST_ENABLE
#define MPSSE_ADBUS4_RCC        TARGET_NRST_GPIO_RCC
#define MPSSE_ADBUS4_PORT       TARGET_NRST_GPIO_PORT
#define MPSSE_ADBUS4_PIN        TARGET_NRST_GPIO_PIN
#define MPSSE_ADBUS4_OPEN_DRAIN 1
#define MPSSE_ADBUS4_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ADBUS5_ENABLE
#define MPSSE_ADBUS5_ENABLE     0
#define MPSSE_ADBUS5_RCC        RCC_APB2Periph_GPIOB
#define MPSSE_ADBUS5_PORT       GPIOB
#define MPSSE_ADBUS5_PIN        GPIO_Pin_5
#define MPSSE_ADBUS5_OPEN_DRAIN 0
#define MPSSE_ADBUS5_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ADBUS6_ENABLE
#define MPSSE_ADBUS6_ENABLE     0
#define MPSSE_ADBUS6_RCC        RCC_APB2Periph_GPIOB
#define MPSSE_ADBUS6_PORT       GPIOB
#define MPSSE_ADBUS6_PIN        GPIO_Pin_8
#define MPSSE_ADBUS6_OPEN_DRAIN 0
#define MPSSE_ADBUS6_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ADBUS7_ENABLE
#define MPSSE_ADBUS7_ENABLE     TARGET_VREF_ENABLE
#define MPSSE_ADBUS7_RCC        TARGET_VREF_GPIO_RCC
#define MPSSE_ADBUS7_PORT       TARGET_VREF_GPIO_PORT
#define MPSSE_ADBUS7_PIN        TARGET_VREF_GPIO_PIN
#define MPSSE_ADBUS7_OPEN_DRAIN 0
#define MPSSE_ADBUS7_IN_MODE    GPIO_Mode_IPD
#define MPSSE_ADBUS7_INPUT_ONLY TARGET_VREF_ENABLE
#endif

#ifndef MPSSE_ACBUS0_ENABLE
#define MPSSE_ACBUS0_ENABLE     0
#define MPSSE_ACBUS0_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS0_PORT       GPIOC
#define MPSSE_ACBUS0_PIN        GPIO_Pin_0
#define MPSSE_ACBUS0_OPEN_DRAIN 0
#define MPSSE_ACBUS0_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS1_ENABLE
#define MPSSE_ACBUS1_ENABLE     0
#define MPSSE_ACBUS1_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS1_PORT       GPIOC
#define MPSSE_ACBUS1_PIN        GPIO_Pin_1
#define MPSSE_ACBUS1_OPEN_DRAIN 0
#define MPSSE_ACBUS1_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS2_ENABLE
#define MPSSE_ACBUS2_ENABLE     0
#define MPSSE_ACBUS2_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS2_PORT       GPIOC
#define MPSSE_ACBUS2_PIN        GPIO_Pin_2
#define MPSSE_ACBUS2_OPEN_DRAIN 0
#define MPSSE_ACBUS2_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS3_ENABLE
#define MPSSE_ACBUS3_ENABLE     0
#define MPSSE_ACBUS3_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS3_PORT       GPIOC
#define MPSSE_ACBUS3_PIN        GPIO_Pin_3
#define MPSSE_ACBUS3_OPEN_DRAIN 0
#define MPSSE_ACBUS3_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS4_ENABLE
#define MPSSE_ACBUS4_ENABLE     0
#define MPSSE_ACBUS4_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS4_PORT       GPIOC
#define MPSSE_ACBUS4_PIN        GPIO_Pin_4
#define MPSSE_ACBUS4_OPEN_DRAIN 0
#define MPSSE_ACBUS4_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS5_ENABLE
#define MPSSE_ACBUS5_ENABLE     0
#define MPSSE_ACBUS5_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS5_PORT       GPIOC
#define MPSSE_ACBUS5_PIN        GPIO_Pin_5
#define MPSSE_ACBUS5_OPEN_DRAIN 0
#define MPSSE_ACBUS5_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS6_ENABLE
#define MPSSE_ACBUS6_ENABLE     0
#define MPSSE_ACBUS6_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS6_PORT       GPIOC
#define MPSSE_ACBUS6_PIN        GPIO_Pin_6
#define MPSSE_ACBUS6_OPEN_DRAIN 0
#define MPSSE_ACBUS6_IN_MODE    GPIO_Mode_IPU
#endif

#ifndef MPSSE_ACBUS7_ENABLE
#define MPSSE_ACBUS7_ENABLE     0
#define MPSSE_ACBUS7_RCC        RCC_APB2Periph_GPIOC
#define MPSSE_ACBUS7_PORT       GPIOC
#define MPSSE_ACBUS7_PIN        GPIO_Pin_7
#define MPSSE_ACBUS7_OPEN_DRAIN 0
#define MPSSE_ACBUS7_IN_MODE    GPIO_Mode_IPU
#endif

/* ============================================================================
 * 7. CMSIS-DAP SWD 硬件 SPI2 加速预留引脚与流水线配置 (与 SPI1 JTAG / USART2 零冲突)
 *    - SWCLK  : PB13 (SPI2_SCK)
 *    - 双线硬件 SPI2 模式 (SWD_SPI_DUAL_WIRE=1):
 *        SWDIO_OUT = PB15 (SPI2_MOSI) --[330R~470R]--> Target SWDIO
 *        SWDIO_IN  = PB14 (SPI2_MISO) ---------------> Target SWDIO
 *    - 单线 Bit-Bang 模式 (SWD_SPI_DUAL_WIRE=0, 无需串联电阻):
 *        SWDIO     = PB14 (单线双向)
 *    - nRST   : PB12 (开漏复位输出)
 * ============================================================================ */
#ifndef SWD_SPI_DUAL_WIRE
#define SWD_SPI_DUAL_WIRE      0 /* 0=单线 PB14 Bit-Bang, 1=双线 PB15(MOSI)+330R~470R+PB14(MISO) */
#endif

/* CMSIS-DAP v2 USB HS 多包流水线深度 (必须为 2 的幂, 1..16; 默认 8 -> 8KB RX/TX 环形队列) */
#ifndef DAP_PACKET_COUNT
#define DAP_PACKET_COUNT       8U
#endif

/* 双线 SPI2 高速 (>=9MHz) 2字节流水线无缝32位突发 + TransferBlock 快速通道 (0=单字节保守, 1=开启) */
#ifndef SWD_SPI_BURST_FAST
#define SWD_SPI_BURST_FAST     1
#endif

#ifndef SWD_SPI_PERIPH
#define SWD_SPI_PERIPH         SPI2
#define SWD_SPI_RCC            RCC_APB1Periph_SPI2
#define SWD_GPIO_RCC           RCC_APB2Periph_GPIOB
#define SWD_CLK_PORT           GPIOB
#define SWD_CLK_PIN            GPIO_Pin_13
#if SWD_SPI_DUAL_WIRE
#define SWD_DIO_PORT           GPIOB
#define SWD_DIO_PIN            GPIO_Pin_15 /* SPI2_MOSI (经 470R 串阻接 SWDIO) */
#define SWD_DIO_IN_PORT        GPIOB
#define SWD_DIO_IN_PIN         GPIO_Pin_14 /* SPI2_MISO (直连 SWDIO 采样) */
#else
#define SWD_DIO_PORT           GPIOB
#define SWD_DIO_PIN            GPIO_Pin_14 /* 当前单线 Bit-Bang 双向 SWDIO */
#define SWD_DIO_IN_PORT        GPIOB
#define SWD_DIO_IN_PIN         GPIO_Pin_15
#endif
#define SWD_NRST_PORT          GPIOB
#define SWD_NRST_PIN           GPIO_Pin_12
#endif

/* ============================================================================
 * 8. XLink USB / CMSIS-DAP 字符串配置 (可通过 XLinkStudio UI 自定义)
 *    注意: XLINK_USB_MANUF_STR 必须保持 "Xilinx" 以保证 Vivado 正常识别
 * ============================================================================ */
#ifndef XLINK_USB_MANUF_STR
#define XLINK_USB_MANUF_STR    "Xilinx"
#endif
#ifndef XLINK_USB_PROD_STR
#define XLINK_USB_PROD_STR     "XLink JTAG"
#endif
#ifndef XLINK_USB_UART_STR
#define XLINK_USB_UART_STR     "XLink UART"
#endif
#ifndef XLINK_USB_DAP_STR
#define XLINK_USB_DAP_STR      "XLink CMSIS-DAP v2"
#endif
#ifndef XLINK_DAP_VENDOR_STR
#define XLINK_DAP_VENDOR_STR   "XLink"
#endif
#ifndef XLINK_DAP_PRODUCT_STR
#define XLINK_DAP_PRODUCT_STR  "XLink CMSIS-DAP v2"
#endif
#ifndef XLINK_USB_SN_PREFIX
#define XLINK_USB_SN_PREFIX    "XL"
#endif

#endif /* BOARD_GD32F350G8 */

/* ============================================================================
 * Bootloader V2.x 共享元数据与防变砖备份寄存器协议 (GD32F350 & CH32V30x 统一)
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
