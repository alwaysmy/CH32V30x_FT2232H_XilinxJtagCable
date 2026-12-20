#include "board.h"

volatile uint32_t g_pll_heartbeat = 0;
volatile uint32_t g_sys_clk_hz = 0;
volatile uint32_t g_clk_cntl = 0;

int main(void)
{
    /* Switch from 10 MHz HSI to 200 MHz PLL (8 MHz external HSE crystal) */
    SYS_SwitchPLLClock(SYS_HSE_BYPASS_OFF);

    g_sys_clk_hz = SYS_GetSysClkFreq();
    g_clk_cntl   = SYS->CLK_CNTL;

    while (1) {
        g_pll_heartbeat++;
        __asm__ volatile ("nop");
    }
}
