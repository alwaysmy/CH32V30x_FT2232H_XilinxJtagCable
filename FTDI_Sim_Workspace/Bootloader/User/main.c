/********************************** (C) COPYRIGHT *******************************
* File Name          : main.c
* Author             : WCH
* Version            : V1.0.1
* Date               : 2025/01/09
* Description        : Main program body.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

/*
 * IAP routine: this routine support USB and UART mode,
 * and you can choose the command method or the IO method to jump to the APP .
 * Key  parameters: CalAddr - address in flash (same in APP), note that this address needs to be unused.
 *                  IAP_CHECKNUM - The value of 'CalAddr' that needs to be modified.
 * Tips :the routine need IAP software version 1.50.
 */

#include "debug.h"
#include "ch32v30x_usbfs_device.h"
#include "ch32v30x_usbhs_device.h"
#include "ch32v30x_gpio.h"
#include "iap.h"
extern u8 End_Flag;

// #define DEBUGPRINT_ENABLE
#ifdef DEBUGPRINT_ENABLE
    #define DEBUG_PRINT(fmt, ...) printf("[DGB] " fmt, ##__VA_ARGS__)
#else
    #define DEBUG_PRINT(fmt, ...) // 空定义，完全移除调试代码
#endif


#define UART_UPDATE_ENABLE 0

#define UPGRADE_MODE_COMMAND   0
#define UPGRADE_MODE_IO        1

#define UPGRADE_MODE   UPGRADE_MODE_COMMAND
/*********************************************************************
 * @fn      IAP_2_APP
 *
 * @brief   IAP_2_APP program.
 *
 * @return  none
 */
static int is_app_valid(void)
{
    uint32_t app_entry = *(volatile uint32_t *)USER_FLASH_Base;
    return (app_entry != 0xE339E339U && app_entry != 0xFFFFFFFFU && app_entry != 0x00000000U);
}

void IAP_2_APP(void)
{
    NVIC_DisableIRQ( USBHS_IRQn );
    NVIC_ClearPendingIRQ( USBHS_IRQn );
    NVIC_DisableIRQ( USBFS_IRQn );
    NVIC_ClearPendingIRQ( USBFS_IRQn );
    USBHS_Device_Init( DISABLE );
    USBHSD->HOST_CTRL=0x00;
    USBHSD->CONTROL=0x00;
    USBHSD->INT_EN=0x00;
    USBHSD->ENDP_CONFIG=0xFFffffff;
    USBHSD->CONTROL&=~USBHS_DEV_PU_EN;
    USBHSD->CONTROL|=USBHS_ALL_CLR|USBHS_FORCE_RST;
    USBHSD->CONTROL=0x00;
    USBFSD->BASE_CTRL=0x06;
    USBFSD->INT_EN=0x00;
    Delay_Ms(50);
    DEBUG_PRINT("jump APP\r\n");
    GPIO_DeInit(BTN_GPIOPORT);
    GPIO_DeInit(GPIOA);
    GPIO_DeInit(GPIOB);
    USART_DeInit(USART3);
    RCC_APB2PeriphClockCmd(BTN_GPIO_RCC, DISABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, DISABLE);
    RCC_APB2PeriphClockCmd( RCC_APB2Periph_GPIOB,DISABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3,DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, DISABLE);
    Delay_Ms(10);
    NVIC_EnableIRQ(Software_IRQn);
    NVIC_SetPendingIRQ(Software_IRQn);
}
/*********************************************************************
 * @fn      main
 *
 * @brief   Main program.
 *
 * @return  none
 */
int main(void)
{
	SystemCoreClockUpdate();
	Delay_Init();
    GPIO_Cfg_init();
    /**SDIPRINT仅限调试的时候使用，如果有打印，下电后不重新接调试器似乎会阻塞**/
	#ifdef DEBUGPRINT_ENABLE
		#if (SDI_PRINT == SDI_PR_OPEN) 
			SDI_Printf_Enable();//上位机波特率无所谓
		#else
			USART_Printf_Init(1000000);
		#endif
	#endif
	
	DEBUG_PRINT("SystemClk:%d\r\n",SystemCoreClock);
	DEBUG_PRINT( "ChipID:%08x\r\n", DBGMCU_GetCHIPID() );
	DEBUG_PRINT("IAP RevA_0.1\r\n");

    /* 检查备份寄存器 BKP_DR1 一次性进 IAP 标志（不写 Flash，兼容全容量 CH32V305/307） */
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
    PWR_BackupAccessCmd(ENABLE);
    u16 bkp_req = BKP_ReadBackupRegister(BKP_DR1);
    if (bkp_req == 0x5AA5)
    {
        BKP_WriteBackupRegister(BKP_DR1, 0x0000); /* 一次性标志，清除后停留在 Bootloader */
        goto bootloader_cfg;
    }

    if(BTN_Check() == 0) //按住按钮上电则不跳转，等待程序更新
    {
        goto bootloader_cfg;
    }
#if UPGRADE_MODE == UPGRADE_MODE_COMMAND
    if (is_app_valid())
    {
        IAP_2_APP();
        while(1);
    }
#elif UPGRADE_MODE == UPGRADE_MODE_IO
    if(BTN_Check() == 0 && is_app_valid())
    {
        IAP_2_APP();
        while(1);
    }
#endif

bootloader_cfg:

    #if UART_UPDATE_ENABLE==1
    USART3_CFG(460800); 
    #endif
    /* USB20 device init */
    USBHS_RCC_Init( );
    USBHS_Device_Init( ENABLE );
    NVIC_EnableIRQ( USBHS_IRQn );
    USBFS_Init( );

    while(BTN_Check() == 0);//���������ⰴ����û�ͷž�ִ����ȥ�ˣ����ڴ�APP������ת������ʱ��ֹͣ����Ȼ�Ǹոմ�APP��������ֱ����תAPP����//USB���ض��˾Ϳ��Է�����

	while(1)
	{
         #if UART_UPDATE_ENABLE==1
        if( USART_GetFlagStatus(USART3, USART_FLAG_RXNE) != RESET){

            UART_Rx_Deal();
        }
        #endif 

        IWDG_ReloadCounter();

// #if UPGRADE_MODE == UPGRADE_MODE_COMMAND
        if ((End_Flag || BTN_Check() == 0) && is_app_valid())
         {
            IAP_2_APP();
            while(1);
         }
// #endif
	}
}
void jump_APP(uint32_t  addr)
{
    __asm volatile("jr %0": :"r"(addr));
    while(1);
}
/*********************************************************************
 * @fn      SW_Handler
 *
 * @brief   This function handles Software exception.
 *
 * @return  none
 */
void SW_Handler(void) {
    // __asm("li  a6, 0x5000"); // ��ת APP
    // __asm("jr  a6");
    jump_APP(USER_FLASH_Base-FLASH_BASE);
    while(1);
}