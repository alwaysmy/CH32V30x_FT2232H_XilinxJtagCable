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
    return SysTick->CNT; // This register is 64Bit //TODO:注意是否实际上是读两次32bit寄存器
}