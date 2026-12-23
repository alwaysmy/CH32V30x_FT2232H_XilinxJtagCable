/*****************************************************************************
* File Name          : main.c
* Author             : xxx
* Version            : V0.1.1
* Date               : 2025/12/03
* Description        : Main program body.
*******************************************************************************/
/*
 * @Note
 * 实际生效的板级引脚与外设映射请以以下文件为准：
 *   - LED / Bootloader 按键 / MPSSE 扩展 GPIO / SWD-SPI2: App/User/board_cfg.h
 *   - JTAG SPI/GPIO 引脚定义: App/User/usbd_ftdi/ftdi.h
 *   - Channel B 串口与 DMA: App/User/usbd_ftdi/cdc_uart.c
 *   - CMSIS-DAP v2 SWD 物理层: App/User/dap/dap_phy_ch32v30x.c
 */
#include "ch32v30x_conf.h"
#include "ch32v30x_it.h"
#include "usb_config.h"
#include "main.h"
#include "board_cfg.h"
#include "led_status.h"
#include "systick_drv.h"
#include "debug.h"


#include "ftdi.h"
#include "usbd_ftdi.h"
#include "ftdi_mpsse.h"
#if (FTDI_DEV != FT232H)
#include "cdc_uart.h"
#endif

/* Global Variable */
volatile u64 time_ms = 0;  //如果用32位，这个绝对时间会在连续运行49.7天后溢出
//虽然这也就是会导致一次超时发送，如果有多个FTDI设备，每个超时时间不同，也无法直接在超时的时候清0，这里直接改成64位
// u32 delta_runtime_ms=0;
static u64 last_tcnt;

void reset_timer(void)
{
    systick_init();
	time_ms = 0;
	last_tcnt = 0;
}
static inline u64 get_timer(void)
{
	volatile uint32_t *cnt32 = (volatile uint32_t *)&SysTick->CNT;
	uint32_t hi1, lo, hi2;
	do {
		hi1 = cnt32[1];
		lo  = cnt32[0];
		hi2 = cnt32[1];
	} while (hi1 != hi2);
	return ((u64)hi1 << 32) | lo;
}
void soft_timer_task(void)
{
	volatile u64 tcnt = get_timer();
    u64 delta_tcnt;
	if(tcnt > last_tcnt){
		delta_tcnt = tcnt-last_tcnt;
	}else{
		delta_tcnt = (UINT64_MAX-last_tcnt)+tcnt+1;
	}
	u32 delta_ms = delta_tcnt/(SYSTICK_FREQ_HZ/1000);

    time_ms = time_ms+delta_ms;

    last_tcnt = delta_ms?(last_tcnt+delta_ms*(SYSTICK_FREQ_HZ/1000)):last_tcnt;  //时间调用是ms级的，因此只在ms变化了之后才更新当前值，由于小于1ms的没算进去，所以这里对当前值保留到ms
}
/******************************************************************************/
void gpio_mode(int group, int bit, int mode, int ioval)
{
	int mreg;
	volatile GPIO_TypeDef *gpio = (GPIO_TypeDef*)(GPIOA_BASE+group*0x0400);

	if(ioval){
		gpio->OUTDR |= 1<<bit;
	}else{
		gpio->OUTDR &= ~(1<<bit);
	}

	if(bit<8){
		mreg = gpio->CFGLR;
		mreg &= ~(0x0f<<(4*bit));
		mreg |= mode<<(4*bit);
		gpio->CFGLR = mreg;
	}else{
		bit -= 8;
		mreg = gpio->CFGHR;
		mreg &= ~(0x0f<<(4*bit));
		mreg |= mode<<(4*bit);
		gpio->CFGHR = mreg;
	}
}

/******************************************************************************/

/******************************************************************************/



void int_enable(int id)
{
    PFIC->IENR[id/32] = 1<<(id&31);
}


void int_disable(int id)
{
    PFIC->IRER[id/32] = 1<<(id&31);
}

// 优先级: 0-7
void int_priority(int id, int p)
{
    PFIC->IPRIOR[id] = p<<5;
}





uint8_t RCC_Configuration( void )
{
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1|RCC_AHBPeriph_SRAM|RCC_AHBPeriph_DMA2,ENABLE);//SRAM DMA2 DMA1,不知道为啥要开sram，示例程序没开，官方USB转JTAG也没开
	RCC_APB2PeriphClockCmd( RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE |
	                        RCC_APB2Periph_USART1 | RCC_APB2Periph_SPI1 | RCC_APB2Periph_TIM1 | RCC_APB2Periph_TIM8, ENABLE );
	/* AFIO clock enable */
	RCC_APB2PeriphClockCmd( RCC_APB2Periph_AFIO, ENABLE );
    RCC_APB1PeriphClockCmd( RCC_APB1Periph_PWR|RCC_APB1Periph_USART3|RCC_APB1Periph_SPI2|RCC_APB1Periph_SPI3|RCC_APB1Periph_UART7|RCC_APB1Periph_UART8, ENABLE );
#if defined(JTAGATSPI3)
    /* A7 CH32V305: SPI3 重映射到 PC10(SCK)/PC11(MISO)/PC12(MOSI) */
    GPIO_PinRemapConfig( GPIO_Remap_SPI3, ENABLE );
#endif
    /* 如果复用，其中的PB3、PB4对应与单片机的JTAG功能,所以必须先禁用JTAG功能 */
#if( DEF_DEBUG_FUN_EN == 1 )
    GPIO_PinRemapConfig( GPIO_Remap_SWJ_Disable, ENABLE );
#endif
	return( 0x00 );
}

#if defined(BOOTLOADER_BTN_ENABLE) && (BOOTLOADER_BTN_ENABLE == 1)
void Btn_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    EXTI_InitTypeDef EXTI_InitStructure = {0};
    NVIC_InitTypeDef NVIC_InitStructure = {0};
    RCC_APB2PeriphClockCmd(BTN_GPIO_RCC | RCC_APB2Periph_AFIO, ENABLE);

    GPIO_InitStructure.GPIO_Pin  = BTN_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(BTN_GPIO_PORT, &GPIO_InitStructure);

    GPIO_EXTILineConfig(BTN_EXTI_PORT_SRC, BTN_EXTI_PIN_SRC);
    EXTI_InitStructure.EXTI_Line    = BTN_EXTI_LINE;
    EXTI_InitStructure.EXTI_Mode    = EXTI_Mode_Interrupt;
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Falling;
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;
    EXTI_Init(&EXTI_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel                   = BTN_EXTI_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 2;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}
#endif
/*********************************************************************
 * @fn      main
 *
 * @brief   Main program.
 *
 * @return  none
 */
extern volatile int m_state;
// uint8_t rb_rx_buffer[1024];
// chry_ringbuffer_t rb;
int main(void)
{
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	SystemCoreClockUpdate();//SetSysClockTo144_HSE中，修改了APB1的速率，从默认的72M修改到144MHz
    RCC_Configuration();//TODO:根据情况调整，去掉不用的外设
	Delay_Init();
    /**SDIPRINT 仅限调试的时候使用，如果有打印，下电后不重新接调试器似乎会阻塞**/
	#if DEBUGPRINT_ENABLE==1
		#if (SDI_PRINT == SDI_PR_OPEN) 
			SDI_Printf_Enable();   //上位机波特率无所谓,// NOTE:记住要在下载选项中打开SDI Printf,如果用WCHLinkUtility 中的功能例如复位,也要勾选SDI Printf
		#else
			USART_Printf_Init(1000000);//
		#endif
	#endif
	// 如果要兼容CH347的串口，需要使用UART7（PC2-TX PC3-RX) , 原设计为PB10-TXD PB11-RXD(USART10)
	led_status_init();
#if defined(BOOTLOADER_BTN_ENABLE) && (BOOTLOADER_BTN_ENABLE == 1)
	Btn_Init();
#endif
    RCC_APB2PeriphClockCmd( RCC_APB2Periph_GPIOC|RCC_APB2Periph_GPIOD|RCC_APB2Periph_AFIO, ENABLE );
    Delay_Ms(20);
	DEBUG_PRINT("SysClk:%d\r\n",SystemCoreClock);
	DEBUG_PRINT( "ChipID:%08x\r\n", DBGMCU_GetCHIPID() );
    DEBUG_PRINT("Firmware: %s\r\n", BUILD_INFO);

    ftdev_init();
	usb_dc_user_init(0,0);
	reset_timer();
    m_state = MPSSE_IDLE;

    uint8_t boot_confirmed = 0;

	while(1){
        /* 持续喂狗（配合 Bootloader V2.0 装甲 A 12.8s IWDG） */
        IWDG_ReloadCounter();

        // 优先在主循环上下文消化 EP0 挂起的状态变更控制请求，消除 ISR 并发竞态
        extern void ftdi_poll_pending_ctrl(void);
        extern void ftdi_poll_extra_intf(void);
        ftdi_poll_pending_ctrl();
        ftdi_poll_extra_intf();
        // 按照ms计时
		soft_timer_task(); 

        /* 稳定运行 500 ms 后向 Bootloader 装甲 B 确认健康启动，清除 BKP_DR1/DR2 试启动/崩溃计数 */
        if (!boot_confirmed && time_ms >= 500U) {
            boot_confirmed = 1U;
            RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
            PWR_BackupAccessCmd(ENABLE);
            BKP_WriteBackupRegister(BKP_DR1, 0x0000U);
            BKP_WriteBackupRegister(BKP_DR2, 0x0000U);
        }

        // 语义化 LED 状态机
        led_status_task(time_ms);

        // Latency Timer 独立于 MPSSE 状态机，避免 Efinity 等不发 0x87 的上位机发生饥饿
        ftdi_timer_handle();
        // 处理从USB传输的命令队列中的命令
		jtag_handle();
#if (FTDI_DEV != FT232H)
        // FT2232H Channel B (USART2 DMA) 无中断竞争轮询
        cdc_uart_poll(0);
#endif
        // 主循环顶层 USBHS SOF 看门狗（防 PHY/SIE 偶发停帧假死，绝不放进嵌套 soft_timer_task）
        extern void ftdi_usbhs_sof_wdg_poll(void);
        ftdi_usbhs_sof_wdg_poll();

        // 延迟执行 EP0 / MPSSE 触发的系统复位 / 跳转 Bootloader（确保 USB ACK 正常发完）
        extern void ftdi_poll_pending_reset(void);
        ftdi_poll_pending_reset();
	}
}

/*********************************************************************
 * @fn      APP_2_IAP
 *
 * @brief   APP_2_IAP program.
 *  //在APP中跳转的方式就是调用系统复位从0位置开始启动，那里就是Bootloader,不需要其他的操作。CH32V30x不支持跳转到官方内置Bootrom（迷惑），只能自己实现bootloader
 * @return  none
 */
void APP_2_IAP(void)
{
    NVIC_SystemReset();
    while(1){
    }
}
#if defined(BOOTLOADER_BTN_ENABLE) && (BOOTLOADER_BTN_ENABLE == 1)
// 中断服务函数 
void EXTI9_5_IRQHandler(void)
{
    // 检查是否是按键触发的中断（不在 ISR 中调用阻塞延时）
    if(EXTI_GetITStatus(BTN_EXTI_LINE) != RESET)
    {
        EXTI_ClearITPendingBit(BTN_EXTI_LINE);
        if(GPIO_ReadInputDataBit(BTN_GPIO_PORT, BTN_GPIO_PIN) == 0)
        {
            RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
            PWR_BackupAccessCmd(ENABLE);
            BKP_WriteBackupRegister(BKP_DR1, BKP_MAGIC_ENTER_BL);
            APP_2_IAP();
        }
    }
}
#endif



/******************************************************************************/
// u64 get_mcycle(void)
// {
// 	u32 h0, h1, low;

// 	do{
// 		h0  = read_csr(mcycleh);
// 		low = read_csr(mcycle);
// 		h1  = read_csr(mcycleh);
// 	}while(h0!=h1);

// 	return ((u64)h0<<32) | low;
// }


/******************************************************************************/
//
// static inline void udelay(u32 us)
// {
// 	// reset_timer();
// 	// u64 end = get_timer() + us*(TIMER_HZ/1000000);
// 	// while(get_timer()<end);
// 	Delay_Us(us);
// }
// static inline void mdelay(u32 ms)
// {
// 	// reset_timer();
// 	// u64 end = get_timer() + ms*(TIMER_HZ/1000);
// 	// while(get_timer()<end);
// 	Delay_Ms(ms);

// }
/******************************************************************************/
// void gpio_set(int group, int bit, int val)
// {
// 	volatile GPIO_TypeDef *gpio = (GPIO_TypeDef*)(GPIOA_BASE+group*0x0400);
// 	int mask = 1<<bit;

// 	if(val)
// 		gpio->BSHR = mask;
// 	else
// 		gpio->BCR = mask;
// }


// int gpio_get(int group, int bit)
// {
// 	volatile GPIO_TypeDef *gpio = (GPIO_TypeDef*)(GPIOA_BASE+group*0x0400);
// 	int mask = 1<<bit;

// 	return (gpio->INDR & mask) ? 1: 0;
// }