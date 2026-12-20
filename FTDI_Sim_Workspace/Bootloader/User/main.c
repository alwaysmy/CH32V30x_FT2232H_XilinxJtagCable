/********************************** (C) COPYRIGHT *******************************
* File Name          : main.c
* Author             : WCH / FTDI_Sim V2.0
* Version            : V2.0.0
* Date               : 2026/04/20
* Description        : Hardened USB IAP Bootloader (Armor A IWDG + Armor B BKP Guard).
*******************************************************************************/

#include "debug.h"
#include "ch32v30x_usbfs_device.h"
#include "ch32v30x_usbhs_device.h"
#include "ch32v30x_gpio.h"
#include "ch32v30x_iwdg.h"
#include "iap.h"

extern u8 End_Flag;

#if defined(DEBUGPRINT_ENABLE) && (DEBUGPRINT_ENABLE == 1)
    #define DEBUG_PRINT(fmt, ...) printf("[BL] " fmt, ##__VA_ARGS__)
#else
    #define DEBUG_PRINT(fmt, ...)
#endif

#define UART_UPDATE_ENABLE 0

/* Bootloader V2.0 固定位置版本元数据 (0x08004FC0, 供 App 和 CMD_IAP_INFO 读取) */
const bl_info_t g_bl_info __attribute__((section(".bl_info"), used)) = {
    .magic     = BL_INFO_MAGIC,
    .ver_major = BL_VER_MAJOR,
    .ver_minor = BL_VER_MINOR,
    .ver_patch = BL_VER_PATCH,
    .flags     = (uint8_t)(BOOTLOADER_BTN_ENABLE ? 0x01U : 0x00U),
    .app_base  = USER_FLASH_Base,
    .flash_end = USER_FLASH_END,
    .name      = "XLINK-BL",
};

static int is_app_valid(void)
{
    uint32_t app_entry = *(volatile uint32_t *)USER_FLASH_Base;
    return (app_entry != 0xE339E339U && app_entry != 0xFFFFFFFFU && app_entry != 0x00000000U);
}

/* 装甲 A：跳入 App 前开启 ~12.8s IWDG (LSI ~40kHz / 128 = 312.5Hz, reload=4000)
 * 对齐 EmoeDAQ IAP：显式使能 LSI 并带超时等待 LSIRDY / PVU / RVU 就绪 */
static void bl_start_iwdg_armor_a(void)
{
    uint32_t t = 100000U;
    RCC_LSICmd(ENABLE);
    while (RCC_GetFlagStatus(RCC_FLAG_LSIRDY) == RESET && t--) {}

    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);
    t = 100000U;
    while (IWDG_GetFlagStatus(IWDG_FLAG_PVU) != RESET && t--) {}
    IWDG_SetPrescaler(IWDG_Prescaler_128);

    t = 100000U;
    while (IWDG_GetFlagStatus(IWDG_FLAG_RVU) != RESET && t--) {}
    IWDG_SetReload(4000U);

    IWDG_ReloadCounter();
    IWDG_Enable();
}

void IAP_2_APP(void)
{
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_ClearPendingIRQ(USBHS_IRQn);
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_ClearPendingIRQ(USBFS_IRQn);
    USBHS_Device_Init(DISABLE);
    USBHSD->HOST_CTRL = 0x00;
    USBHSD->CONTROL = 0x00;
    USBHSD->INT_EN = 0x00;
    USBHSD->ENDP_CONFIG = 0xFFffffff;
    USBHSD->CONTROL &= ~USBHS_DEV_PU_EN;
    USBHSD->CONTROL |= USBHS_ALL_CLR | USBHS_FORCE_RST;
    USBHSD->CONTROL = 0x00;
    USBFSD->BASE_CTRL = 0x06;
    USBFSD->INT_EN = 0x00;
    Delay_Ms(50);

    DEBUG_PRINT("jump APP\r\n");

    BL_LED_Set(0);
    GPIO_DeInit(LED_GPIOPORT);
#if BOOTLOADER_BTN_ENABLE
    GPIO_DeInit(BTN_GPIOPORT);
#endif
    GPIO_DeInit(GPIOA);
    GPIO_DeInit(GPIOB);
    USART_DeInit(USART3);
    RCC_APB2PeriphClockCmd(LED_GPIO_RCC, DISABLE);
#if BOOTLOADER_BTN_ENABLE
    RCC_APB2PeriphClockCmd(BTN_GPIO_RCC, DISABLE);
#endif
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, DISABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, DISABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, DISABLE);
    Delay_Ms(10);

    /* 开启装甲 A 看门狗，防止坏固件死锁 */
    bl_start_iwdg_armor_a();

    NVIC_EnableIRQ(Software_IRQn);
    NVIC_SetPendingIRQ(Software_IRQn);
}

int main(void)
{
    uint16_t bkp_dr1;
    uint16_t bkp_dr2;
    uint32_t led_tick = 0;
    uint8_t  led_on = 0;

    SystemCoreClockUpdate();
    Delay_Init();
    GPIO_Cfg_init();

#if defined(DEBUGPRINT_ENABLE) && (DEBUGPRINT_ENABLE == 1)
    #if (SDI_PRINT == SDI_PR_OPEN)
        SDI_Printf_Enable();
    #else
        USART_Printf_Init(1000000);
    #endif
#endif

    DEBUG_PRINT("SystemClk:%d\r\n", SystemCoreClock);
    DEBUG_PRINT("ChipID:%08x\r\n", DBGMCU_GetCHIPID());
    DEBUG_PRINT("FTLINK-BL V%u.%u.%u\r\n", BL_VER_MAJOR, BL_VER_MINOR, BL_VER_PATCH);

    bkp_dr1 = BL_BKP_Read(BKP_DR1);
    bkp_dr2 = BL_BKP_Read(BKP_DR2);

    /* 1. App 主动请求一次性进入 Bootloader */
    if (bkp_dr1 == BKP_MAGIC_ENTER_BL) {
        BL_BKP_Write(BKP_DR1, 0x0000U);
        goto bootloader_cfg;
    }

    /* 2. 装甲 B：擦写中断或试启动失败 (DIRTY)，强制停留在 Bootloader */
    if (bkp_dr2 == BKP_UPGRADE_DIRTY) {
        goto bootloader_cfg;
    }

    /* 3. 可选硬件按键强制进入 Bootloader (默认关闭) */
#if BOOTLOADER_BTN_ENABLE
    if (BTN_Check() == 0) {
        goto bootloader_cfg;
    }
#endif

    /* 4. 校验 App 有效性及启动护卫 */
    if (is_app_valid()) {
        if (bkp_dr2 == BKP_UPGRADE_TRIAL) {
            /* 一次性试启动：先标 DIRTY，App 稳定运行后需清零 BKP_DR2 */
            BL_BKP_Write(BKP_DR2, BKP_UPGRADE_DIRTY);
        } else {
            /* 3-strike 连续崩溃护卫 */
            uint16_t cnt = 0;
            if ((bkp_dr1 & 0xFFF0U) == BKP_BOOT_CNT_BASE) {
                cnt = bkp_dr1 & 0x000FU;
                if (cnt >= BKP_BOOT_CNT_MAX) {
                    BL_BKP_Write(BKP_DR1, 0x0000U);
                    goto bootloader_cfg;
                }
            }
            BL_BKP_Write(BKP_DR1, (uint16_t)(BKP_BOOT_CNT_BASE | (cnt + 1U)));
        }
        IAP_2_APP();
        while (1);
    }

bootloader_cfg:
#if UART_UPDATE_ENABLE == 1
    USART3_CFG(460800);
#endif
    USBHS_RCC_Init();
    USBHS_Device_Init(ENABLE);
    NVIC_EnableIRQ(USBHS_IRQn);
    USBFS_Init();

#if BOOTLOADER_BTN_ENABLE
    while (BTN_Check() == 0) {
        IWDG_ReloadCounter();
        Delay_Ms(10);
    }
#endif

    while (1) {
#if UART_UPDATE_ENABLE == 1
        if (USART_GetFlagStatus(USART3, USART_FLAG_RXNE) != RESET) {
            UART_Rx_Deal();
        }
#endif
        IWDG_ReloadCounter();

        /* 2 Hz 对称闪烁 (250 ms 亮 / 250 ms 灭)，清晰指示处于 IAP 模式 */
        Delay_Ms(10);
        if (++led_tick >= 25U) {
            led_tick = 0;
            led_on = !led_on;
            BL_LED_Set(led_on);
        }

        if (End_Flag && is_app_valid()) {
            /* 等待 USB 最后一个 ACK 发完，标记试启动护卫后跳入新 App */
            Delay_Ms(60);
            BL_BKP_Write(BKP_DR2, BKP_UPGRADE_DIRTY);
            BL_BKP_Write(BKP_DR1, (uint16_t)(BKP_BOOT_CNT_BASE | 1U));
            IAP_2_APP();
            while (1);
        }
#if BOOTLOADER_BTN_ENABLE
        if (BTN_Check() == 0 && is_app_valid()) {
            BL_BKP_Write(BKP_DR2, 0x0000U);
            BL_BKP_Write(BKP_DR1, (uint16_t)(BKP_BOOT_CNT_BASE | 1U));
            IAP_2_APP();
            while (1);
        }
#endif
    }
}

void jump_APP(uint32_t addr)
{
    __asm volatile("jr %0" : : "r"(addr));
    while (1);
}

void SW_Handler(void)
{
    jump_APP(USER_FLASH_Base - FLASH_BASE);
    while (1);
}
