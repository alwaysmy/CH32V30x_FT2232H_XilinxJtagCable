
#ifndef _FTDI_H_
#define _FTDI_H_


#define JTAG_GPIOPORT GPIOB  //这个是移植准备的，目前没用上，因为这样只限定了一组IO都在GPIOB上

//下面都是从旧程序搬的,库里面包含了同名，所以修改掉了
/******************************************************************************/
#if !defined(__CH32V30x_H) && !defined(BOARD_GD32F350G8)
#define GPIOA_BASE      0x40010800  // GPIOA
#define GPIOB_BASE      0x40010c00  // GPIOB
                                   // 如果4个IO不在同一个bank，则需要另外一个寄存器保存另一个BASE。
// #define GPIO_BASE      0x40011000  // GPIOC
#define GPIOC_BASE      0x40011000  // GPIOC
#define GPIOD_BASE     0x40011400  // GPIOD
#endif

//-----------下面这几个要自己改

/* 使用硬件SPI1 + DMA来优化传输速度 */
#ifndef USE_HWSPI
#define USE_HWSPI 1
#endif

#if defined(BOARD_A7_CH32V305)
#define JTAGATSPI3
#else
#define JTAGATSPI1
#endif
#ifdef JTAGATSPI1
    // PMODMaster J103: PA4=TMS, PA5=TCK, PA6=TDO, PA7=TDI
    #define TCK_BASE GPIOA_BASE
    #define TMS_BASE GPIOA_BASE
    #define TDI_BASE GPIOA_BASE
    #define TDO_BASE GPIOA_BASE

    #define TCK_PORT GPIOA
    #define TMS_PORT GPIOA
    #define TDI_PORT GPIOA
    #define TDO_PORT GPIOA

    #define TCK_GROUP 0
    #define TDI_GROUP 0
    #define TDO_GROUP 0
    #define TMS_GROUP 0

    #define GPIO_TCK  5     // PA5 (J103 Pin 4)
    #define GPIO_TMS  4     // PA4 (J103 Pin 1)
    #define GPIO_TDI  7     // PA7 (J103 Pin 2)
    #define GPIO_TDO  6     // PA6 (J103 Pin 3)
#elif defined(JTAGATSPI3)
    //-----------------------
    #define TCK_BASE GPIOC_BASE
    #define TMS_BASE GPIOD_BASE
    #define TDI_BASE GPIOC_BASE
    #define TDO_BASE GPIOC_BASE
    //TODO:目前TCK TDI TDO的base共用TCK_BASE,要一样
    #define TCK_PORT GPIOC
    #define TMS_PORT GPIOD
    #define TDI_PORT GPIOC
    #define TDO_PORT GPIOC

    #define TCK_GROUP 2
    #define TDI_GROUP 2
    #define TDO_GROUP 2
    #define TMS_GROUP 3

    //这几个宏定义凑合用吧，搞得到处都是的
    #define GPIO_TCK  10    //pin14     //13 //PC10
    #define GPIO_TMS  2     //Pin15     //12 //PD2
    #define GPIO_TDI  12    //pin11     //15 //PC12
    #define GPIO_TDO  11    //Pin12     //14 //PC11
#elif defined(JTAGATSPI2)
    //-----------------------
    #define TCK_BASE GPIOB_BASE
    #define TMS_BASE GPIOB_BASE
    #define TDI_BASE GPIOB_BASE
    #define TDO_BASE GPIOB_BASE
    //TODO:目前TCK TDI TDO的base共用TCK_BASE,要一样
    #define TCK_PORT GPIOB
    #define TMS_PORT GPIOB
    #define TDI_PORT GPIOB
    #define TDO_PORT GPIOB
    #define TCK_GROUP 1
    #define TDI_GROUP 1
    #define TDO_GROUP 1
    #define TMS_GROUP 1
    #define GPIO_TCK  13    //pin14     //13 //PC10
    #define GPIO_TMS  12     //Pin15     //12 //PD2
    #define GPIO_TDI  15    //pin11     //15 //PC12
    #define GPIO_TDO  14    //Pin12     //14 //PC11
#endif //TEST DEFINE

//------------下面的不用改
#define GPIO_IN        0x08 //输入寄存器偏地址
// #define GPIO_OUTD       0x0C //输出数据寄存器偏移地址
#define GPIO_SET       0x10 //BSHR 置位复位寄存器地址
#define GPIO_CLR       0x14 //BCR复位寄存器地址


#define TCK_MASK       (1<<GPIO_TCK)
#define TMS_MASK       (1<<GPIO_TMS)
#define TDI_MASK       (1<<GPIO_TDI)

#define TDO_SHIFT_MSB  GPIO_TDO
#define TDO_SHIFT_LSB  (GPIO_TDO-7)   // 如果GPIO编号小于7，对应的移位指令要改为左移。


#define DIR_OUT 1  // push-poll output
#define DIR_IN  4  // float input

//注意，__ASSEMBLY__ 需要自己添加进汇编预处理定义,下面的不要让汇编器处理，因为这个头文件被汇编代码包含了
#ifndef __ASSEMBLY__ 
#include "stdint.h"
// #include "ch32v30x.h"
extern void  usb_dc_user_init(uint8_t busid, uintptr_t reg_base);
int jtag_setup(void);
int jtag_exit(void);
int mpsse_execute(uint8_t *req, int req_size);
void jtag_flush_resp(uint8_t busid);
void jtag_write(uint8_t byte);
void jtag_write_bulk(const uint8_t *src, int len);
void jtag_handle(void);

u8 jtag_trans_msb_0(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_msb_1(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_lsb_0(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_lsb_1(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_tms_0(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_tms_1(u8 data, u16 bcnt, u16 delay);

void ftdi_timer_handle(void);

extern void JTAG_Port_SwTo_SPIMode( u8 fisrtbit,u8 cpol);
extern void JTAG_Port_SwTo_GPIOMode( void );

#endif

/******************************************************************************/


#endif

