
#ifndef _MAIN_H_
#define _MAIN_H_

#ifdef BOARD_GD32F350G8
#include "gd32f3x0.h"
#ifdef BIT
#undef BIT
#endif
#include <stdint.h>
#include <stddef.h>
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#define USB_IRQ_NUM USBFS_IRQn
#else
#include "ch32v30x.h"
#define USB_IRQ_NUM USBHS_IRQn
#endif
// #include "cherryrb/chry_ringbuffer.h"

#define APP_VER_MAJOR    1U
#define APP_VER_MINOR    6U
#define APP_VER_PATCH    0U
#define FIRMWARE_VERSION "V1.6.0"
#define BUILD_INFO FIRMWARE_VERSION " (" __DATE__ " " __TIME__ ")"

#ifndef DEBUGPRINT_ENABLE
#define DEBUGPRINT_ENABLE 0
#endif
#if DEBUGPRINT_ENABLE==1
    #define DEBUG_PRINT(fmt, ...) printf("[DGB] " fmt, ##__VA_ARGS__)
#else
    #define DEBUG_PRINT(fmt, ...) // 空定义，完全移除调试代码
#endif


#ifndef NULL
#define NULL ((void*)0)
#endif
// typedef struct
// {
// 	uint32_t CTLR;
// 	uint32_t SR;
// 	uint32_t CNTL;
// 	uint32_t CNTH;
// 	uint32_t CMPLR;
// 	uint32_t CMPHR;
// }SYSTICK_REGS;

// #define SYSTICK ((volatile SYSTICK_REGS*) 0xe000f000)
// typedef struct
// {
// 	uint32_t ECR;
// 	uint32_t PCFR1;
// 	uint32_t EXTICR[4];
// 	uint32_t unuse_18;
// 	uint32_t PCFR2;
// }AFIO_REGS;


typedef struct
{
	uint32_t STATR;
	uint32_t DATAR;
	uint32_t BRR;
	uint32_t CTLR1;
	uint32_t CTLR2;
	uint32_t CTLR3;
	uint32_t GPR;
}UART_REGS;
typedef struct
{
	uint32_t CFGR;
	uint32_t CNTR;
	uint32_t PADDR;
	uint32_t MADDR;
	uint32_t unuse;
}DMACH_REGS;
typedef struct
{
	uint32_t INTFR;
	uint32_t INTFCR;
	DMACH_REGS CH[8];
}DMA_REGS;
#define REG(x) (*(volatile unsigned int*)(x))

#define DMA_1 ((volatile DMA_REGS*) 0x40020000)
#define UARTCH1 ((volatile UART_REGS*) 0x40013800)
#define UARTCH3 ((volatile UART_REGS*) 0x40004800)
#define DMA_2 ((volatile DMA_REGS*) 0x40020400)  //避免和库定义DMAx冲突，加个下划线，后面再修改
#define UARTCH7 ((volatile UART_REGS*) 0x40001C00)

/******************************************************************************/
#define SYSCLK_FREQ  144000000
#define AHBCLK_FREQ  SYSCLK_FREQ
#define APB1CLK_FREQ AHBCLK_FREQ
#define APB2CLK_FREQ AHBCLK_FREQ


/* SPI操作相关宏定义 */
#define CTLR1_SPE_Set          ((uint16_t)0x0040)
#define CTLR1_SPE_Reset        ((uint16_t)0xFFBF)

/******************************************************************************/

extern volatile u64 time_ms;
// extern uint8_t rb_rx_buffer[1024];
// extern chry_ringbuffer_t rb;

void system_init(void);
void APP_2_IAP(void);
u64 get_mcycle(void);
#ifndef BOARD_GD32F350G8
void timer_init(void);
#else
void Delay_Ms(uint32_t ms);
#endif
void reset_timer(void);
// void udelay(u32 us);
// void mdelay(u32 ms);


void int_priorit(int id, int priorit);
void int_enable(int id);
void int_disable(int id);

void uart1_init(int baudrate);
int  _getc(int tmout);
void _putc(int ch);
void _puts(char *str);


void gpio_mode(int group, int bit, int mode, int pullup);
// void gpio_set(int group, int bit, int val);
// int  gpio_get(int group, int bit);


/******************************************************************************/



// int printk(char *fmt, ...);
// int sprintk(char *sbuf, const char *fmt, ...);
void hex_dump(char *str, void *addr, int size);

unsigned int strlen(const char *s);
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, unsigned int n);
int strcasecmp(const char *s1, const char *s2);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, unsigned int n);
char *strchr(const char *s1, int ch);
unsigned long strtoul(const char *str, char **endptr, int requestedbase);

void *memset(void *s, int v, unsigned int n);
void *memcpy(void *to, const void *from, unsigned int n);
int memcmp(const void *dst, const void *src, unsigned int n);


void simple_shell(void);

/******************************************************************************/

#endif

