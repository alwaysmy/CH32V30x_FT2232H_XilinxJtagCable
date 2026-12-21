#include "main.h"
#include "systick_drv.h"
void systick_init()
{
	SysTick->SR &=~STK_SR_CNTIF;                    //计数器状态清空
	// SysTick->CMP = 0;                            //比较计数器，这里不管
	// SysTick->CNT = 0;                            // 计数值归零，不用，用CTLR来清空
	SysTick->CTLR = STK_CTLR_INIT|STK_CTLR_STE;     //清空，使能,设置为系统时钟8分频
}
u64 systick_get()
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