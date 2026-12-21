/*****************************************************************************
* File Name          : main.c
* Author             : xxx
* Version            : V0.1.1
* Date               : 2025/12/03
* Description        : Main program body.
*******************************************************************************/
/*
 *@Note
 USART Print debugging routine:
 USART3_Tx(PB10).
 This example demonstrates using USART3_Tx(PB10) as a print debug port output.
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

// #include "cherryrb/chry_ringbuffer.h"

/* Global typedef */

/* Global define */
#define PIN_LED_OUT( d )          if( d ) GPIOC->BSHR = GPIO_Pin_8; else GPIOC->BCR = GPIO_Pin_8; 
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

void LED_Init()
{
    GPIO_InitTypeDef  GPIO_InitStructure;
	RCC_APB2PeriphClockCmd( RCC_APB2Periph_GPIOC, ENABLE ); 
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8; 
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
}
//TODO:原版实现是在jtag_setup();里面,会在SIO_SET_BITMODE_REQUEST:里面调用一次,可以替换
void JTGA_IO_Init()
{
    // TCK: 
    // TMS: 
    // TDI: 
    // TDO: 
    GPIO_InitTypeDef  GPIO_InitStructure;
    GPIO_InitStructure.GPIO_Pin = GPIO_TMS|GPIO_TCK|GPIO_TDI; //13 14 10
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(JTAG_GPIOPORT, &GPIO_InitStructure); //这样写不合适，如果每个引脚不在一个端口上

    GPIO_InitStructure.GPIO_Pin = GPIO_TDO; //13 14 10
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;//上拉下拉无所谓,对面是输出,这里参照原设计上拉
    GPIO_Init(JTAG_GPIOPORT, &GPIO_InitStructure);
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
void Periph_Init()
{
    JTGA_IO_Init();
}

/*********************************************************************
 * @fn      USARTx_CFG
 *
 * @brief   Initializes the USART2 & USART3 peripheral.
 *
 * @return  none
 */
void USARTx_CFG(void)
{
    GPIO_InitTypeDef  GPIO_InitStructure = {0};
    USART_InitTypeDef USART_InitStructure = {0};

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2 | RCC_APB1Periph_USART3, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);

    /* USART2 TX-->A.2   RX-->A.3 */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    /* USART3 TX-->B.10  RX-->B.11 */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_11;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    USART_InitStructure.USART_BaudRate = 115200;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;

    USART_Init(USART2, &USART_InitStructure);
    USART_Init(USART3, &USART_InitStructure);

    DMA_Cmd(DMA1_Channel7, ENABLE); /* USART2 Tx */
    DMA_Cmd(DMA1_Channel6, ENABLE); /* USART2 Rx */
    DMA_Cmd(DMA1_Channel2, ENABLE); /* USART3 Tx */
    DMA_Cmd(DMA1_Channel3, ENABLE); /* USART3 Rx */

    USART_Cmd(USART2, ENABLE);
    USART_Cmd(USART3, ENABLE);
}
/*********************************************************************
 * @fn      USART7_CFG
 *
 * @brief   Initializes the USART7 peripheral.建议波特率 460800 （更高的没测过），原则上PC修改应该反映到串口配置，这里先不管
 *
 * @return  none
 */
void UART7_CFG(uint32_t baudrate) 
{
    GPIO_InitTypeDef  GPIO_InitStructure = {0};
    USART_InitTypeDef USART_InitStructure = {0};
	NVIC_InitTypeDef  NVIC_InitStructure = {0};

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_UART7, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);

    /* UART7 TX-->C.2   RX-->C.3 */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    USART_InitStructure.USART_BaudRate = baudrate;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;

    USART_Init(UART7, &USART_InitStructure);
	USART_ITConfig(UART7, USART_IT_RXNE, ENABLE);

	NVIC_InitStructure.NVIC_IRQChannel = UART7_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

	NVIC_InitStructure.NVIC_IRQChannel = DMA2_Channel9_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    DMA_Cmd(DMA2_Channel8, ENABLE); /* USART7 Tx */
    DMA_Cmd(DMA2_Channel9, ENABLE); /* USART7 Rx */

    USART_Cmd(UART7, ENABLE);
}

/*********************************************************************
 * @fn      DMA_INIT
 *72 & USART3.
 *
 * @return  none
 */

void DMA_INIT(void)
{
    DMA_InitTypeDef DMA_InitStructure = {0};
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA2, ENABLE);

    DMA_DeInit(DMA2_Channel8);
    DMA_InitStructure.DMA_PeripheralBaseAddr = (u32)(&UART7->DATAR); /* USART2->DATAR:0x40004404 */
    // DMA_InitStructure.DMA_MemoryBaseAddr = (u32)TxBuffer1;
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralDST;
    // DMA_InitStructure.DMA_BufferSize = TxSize1;
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    DMA_InitStructure.DMA_Mode = DMA_Mode_Normal;
    DMA_InitStructure.DMA_Priority = DMA_Priority_VeryHigh;
    DMA_InitStructure.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(DMA2_Channel8, &DMA_InitStructure);

    DMA_DeInit(DMA2_Channel9);
    DMA_InitStructure.DMA_PeripheralBaseAddr = (u32)(&UART7->DATAR);
    // DMA_InitStructure.DMA_MemoryBaseAddr = (u32)RxBuffer1;
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralSRC;
    // DMA_InitStructure.DMA_BufferSize = TxSize2;
    DMA_Init(DMA2_Channel9, &DMA_InitStructure);
}

#if (USE_HWSPI==1)
/***************************************************************************//**
 * @brief DevSpi_Init, 这个函数只在main初始化的时候调用一次,0,1,0,SPI_BaudRatePrescaler_4,SPI_FirstBit_MSB
*******************************************************************************/
void DevSpi_Init(SPI_TypeDef *SPIx,uint8_t clk_pol,uint16_t spi_div,uint16_t first_bit)
{
    SPI_InitTypeDef  SPI_InitStructure = {0};
	// GPIO_InitTypeDef GPIO_InitStructure={0};

	//打开外设时钟 //这个直接在外部打开吧

	/* 复位SPI,以便清除SPI_I2S_FLAG_RXNE位 */
    // RCC_APB1PeriphResetCmd( RCC_APB1Periph_SPI3 | RCC_APB1Periph_SPI3, ENABLE );
    // RCC_APB1PeriphResetCmd( RCC_APB1Periph_SPI3 | RCC_APB1Periph_SPI3, DISABLE );
    // SPIx->HSCR |= ( 1 << 0 );

	/* 配置相关引脚 */
    #if 0
    // GPIO_SetBits( GPIOB, GPIO_Pin_12 ); 
    // GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2;//CS-TMS 这个不用配置TODO：和jtag初始化合并
    // GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
 	// // GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    // GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // GPIO_Init(GPIOD, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10; //SPI3 CLK --TCK  //这个必须要用的时候切换
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_10MHz;
    GPIO_Init( GPIOC, &GPIO_InitStructure );

    // GPIO_InitStructure.GPIO_Pin = GPIO_Pin_11; //SPI3 MISO --GPIO_TDO  //这个好像是兼容的，都是输入
    // // GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
	// GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;//不要上拉或者下拉
    // GPIO_Init( GPIOC, &GPIO_InitStructure );//光去掉这一组配置就能提升0.8us

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_12; //SPI3 MOSI  --GPIO_TDI  --这个必须要用的时候切换
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init( GPIOC, &GPIO_InitStructure );
    #endif

    // SPI_SSOutputCmd( SPIx, ENABLE );//使能片选输出

    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = clk_pol;//SPI_CPOL_Low 0，SPI_CPOL_High 2 //SPI_CPOL_Low
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;//SPI_CPHA_1Edge 0，SPI_CPHA_2Edge 1 //SPI_CPHA_2Edge
    SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStructure.SPI_BaudRatePrescaler = spi_div;
    SPI_InitStructure.SPI_FirstBit = first_bit;

    SPI_Init( SPIx, &SPI_InitStructure );

    /* 判断是否接收标志为1,如果是则读取数据寄存器清0(CH32V307的S[I2\SPI3,该位默认值为1) */
    if( SPI_I2S_GetFlagStatus( SPIx, SPI_I2S_FLAG_RXNE ) == SET )
    {
        SPIx->DATAR;
    }
    SPIx->CTLR1 |= CTLR1_SPE_Set;
    // SPI_Cmd( SPIx, ENABLE );//使能SPI外设
}

/*******************************************************************************
* Function Name  : JTAG_Port_SwTo_SPIMode
* Description    : JTAG接口设置为SPI模式
* Input          : None
* Output         : None
* Return         : None
*******************************************************************************/
void JTAG_Port_SwTo_SPIMode( u8 fisrtbit,u8 cpol) //时钟相位保持为0，时钟极性根据需要切换，TODO:考虑把时钟分频也加入，还是只在配置速率的时候切
{
    u32 temp;

    /* SPI2：PB13,PB15: 复用推挽输出 ,50MHz; PB14: 浮空输入 */
    /* SPI3：PC10,PC12: 复用推挽输出 ,50MHz; PC11: 浮空输入 */
    temp = GPIOC->CFGHR;//配置寄存器的高位（PIN8-PIN15)
    // temp &= 0xFFF000FF; // 掩码，读出10 11 12PIN以外的配置
    // temp |= 0x000B4B00; //PC10 TCK:0xB,PC11:0x4,PC12 TDI:0xB
    // GPIOC->CFGHR = temp;
    temp &= 0xFFF0F0FF; // 掩码，读出10 12PIN以外的配置
    temp |= 0x000B0B00; //PC10 TCK:0xB,PC12 TDI:0xB  (复用推挽50M)
    GPIOC->CFGHR = temp;

    // if(fisrtbit)
    //     SPI3->CTLR1|=SPI_FirstBit_LSB;
    // else
    // /* 使能SPI */
    // SPI3->CTLR1 |= CTLR1_SPE_Set; //启用SPI //不纠结寄存器配置了，后面直接写四个函数得了，TODO:先测试
    DevSpi_Init(SPI3,cpol,SPI_BaudRatePrescaler_8,fisrtbit);//SPI_BaudRatePrescaler_16->9M;//8 18M
}
/*******************************************************************************
* Function Name  : JTAG_Port_SwTo_GPIOMode
* Description    : JTAG接口设置为GPIO模式
* Input          : None
* Output         : None
* Return         : None
*******************************************************************************/
void JTAG_Port_SwTo_GPIOMode( void ) //TODO:目前这个不方便移植
{
    u32 temp;
    /* SPI3：PC10,PC12: 复用推挽输出 ,50MHz; PC11: 浮空输入 */
    /* PB13,PB15: 通用推挽输出  ,50MHz; PB14: 输入上拉 */
    // TMS一直是GPIO，不要动TMS
    temp = GPIOC->CFGHR;
    // temp &= 0xFFF000FF;
    // temp |= 0x00038300;
    // GPIOC->CFGHR = temp;
    temp &= 0xFFF0F0FF; // 掩码，读出10 12PIN以外的配置
    temp |= 0x00030300; //10 12配置为通用50M推挽
    GPIOC->CFGHR = temp;

    // GPIOC->BSHR |= (((uint32_t)0x01 ) << 11 );//原来：置位PB14,现在置位PC11（TDO，输入） //TODO: 置位好像和配置输出1是一样的，应该就是上拉 //这个本身也没清掉吧//TODO:注意检查

    SPI3->CTLR1 &= CTLR1_SPE_Reset;
}
    #if 0
    void hw_spi_off()
    {
        
        //需要根据时钟极性先设置时钟线的GPIO电平来保持

        //IO切换到GPIO,关闭SPI
        JTAG_Port_SwTo_GPIOMode();

    }
    void hw_spi_on()
    {
        //只做最小化配置，其他的都在初始化里面配置完成
        //1、TCK TDI TDO从GPIO切换到SPI
        JTAG_Port_SwTo_SPIMode(SPI_FirstBit_LSB,SPI_CPHA_2Edge);
        //2、SPI模式根据需要改变
        //MSB位和out clk edge

    }
    #endif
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