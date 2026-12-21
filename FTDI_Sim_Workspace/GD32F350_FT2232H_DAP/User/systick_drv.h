#ifndef _SYSTICK_DRV_H_
#define _SYSTICK_DRV_H_

#include "main.h"

/*系统计数状态寄存器相关定义*/  // 就下面一个BIT可用
#define STK_SR_CNTIF (1)        // BIT0 ，1为up cnt达到了比较值或者down cnt达到了0
/*系统计数控制寄存器*/
#define STK_CTLR_SWIE (1 << 31)  // BIT31,1开软件触发中断，需要软件清0
#define STK_CTLR_INIT (1 << 5)   // BIT5，计数器值更新，up cnt时候更新为0，down cnt计数的时候更新为比较值
#define STK_CTLR_MODE (1 << 4)   // BIT4，1为向下计数，0为up cnt
#define STK_CTLR_STRE (1 << 3)   // BIT3,比较值自动重载，0：向上到比较值后继续向上（就是不管），向下到0重新到最大值；1：向上计数到比较值归零，向下计数到0后归比较值
#define STK_CTLR_STCLK (1 << 2)  // BIT2,选择时钟，0为HCLK/8 ，1为HCLK
#define STK_CTLR_STIE (1 << 1)   // BIT1,1开启计数器中断
#define STK_CTLR_STE (1)         // BIT0,1开启Systick

/* Global define */
#define SYSTICK_FREQ_HZ (SYSCLK_FREQ/8)

//----Functions----
extern void systick_init();

#endif  // _SYSTICK_DRV_H_