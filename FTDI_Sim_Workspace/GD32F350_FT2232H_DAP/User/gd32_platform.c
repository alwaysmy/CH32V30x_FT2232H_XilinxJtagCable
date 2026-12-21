#include "main.h"
#include "board_cfg.h"
#include "led_status.h"
#include "usbd_core.h"
#include "usb_dwc2_param.h"
#include "ftdi.h"
#include "usbd_ftdi.h"
#include "ftdi_mpsse.h"

#define USBFS_REG_BASE 0x50000000U

/* ============================================================================
 * 1. 1 ms SysTick 时基 (96 MHz SystemCoreClock)
 * ============================================================================ */
volatile u64 time_ms = 0;

static u64 get_time_ms_atomic(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    u64 now = time_ms;
    __set_PRIMASK(primask);
    return now;
}

void SysTick_Handler(void)
{
    time_ms++;
}

void reset_timer(void)
{
    time_ms = 0;
    SysTick_Config(SystemCoreClock / 1000U);
}

void soft_timer_task(void)
{
    /* SysTick_Handler 直接递增 time_ms */
}

void Delay_Ms(uint32_t ms)
{
    u64 target = get_time_ms_atomic() + ms;
    while (get_time_ms_atomic() < target) {
        __NOP();
    }
}

/* ============================================================================
 * 2. 状态指示 LED (PB0, 高电平点亮)
 * ============================================================================ */
static uint8_t s_led_configured = 0;
static u64     s_led_act_until  = 0;
static u64     s_led_err_until  = 0;

static inline void led_hw_set(uint8_t on)
{
#if defined(LED_STATUS_ENABLE) && (LED_STATUS_ENABLE == 1)
    if (on) {
        GPIO_BOP(LED_GPIO_PORT) = LED_GPIO_PIN;
    } else {
        GPIO_BC(LED_GPIO_PORT) = LED_GPIO_PIN;
    }
#else
    (void)on;
#endif
}

void led_status_init(void)
{
#if defined(LED_STATUS_ENABLE) && (LED_STATUS_ENABLE == 1)
    rcu_periph_clock_enable(LED_GPIO_RCU);
    gpio_mode_set(LED_GPIO_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, LED_GPIO_PIN);
    gpio_output_options_set(LED_GPIO_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, LED_GPIO_PIN);
    led_hw_set(0);
#endif
}

void led_set_configured(uint8_t configured)
{
    s_led_configured = configured;
}

void led_notify_activity(void)
{
    s_led_act_until = time_ms + 30U;
}

void led_notify_error(void)
{
    s_led_err_until = time_ms + 300U;
}

void led_status_task(uint64_t now_ms)
{
    if (now_ms < s_led_err_until) {
        led_hw_set(((now_ms / 50U) & 1U) ? 1U : 0U);
    } else if (now_ms < s_led_act_until) {
        led_hw_set(((now_ms / 25U) & 1U) ? 1U : 0U);
    } else if (s_led_configured) {
        led_hw_set(1U);
    } else {
        led_hw_set(((now_ms / 500U) & 1U) ? 1U : 0U);
    }
}

/* ============================================================================
 * 3. GD32 GPIO 模式辅助函数 (兼容 ftdi_mpsse.c 的 gpio_mode 调用)
 * ============================================================================ */
void gpio_mode(int group, int bit, int mode, int pullup)
{
    uint32_t port = (group == 0) ? GPIOA : GPIOB;
    uint32_t pin  = (1UL << (uint32_t)bit);

    if (mode == DIR_OUT) {
        if (pullup) {
            GPIO_BOP(port) = pin;
        } else {
            GPIO_BC(port) = pin;
        }
        gpio_mode_set(port, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, pin);
        gpio_output_options_set(port, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, pin);
    } else {
        gpio_mode_set(port, GPIO_MODE_INPUT, pullup ? GPIO_PUPD_PULLUP : GPIO_PUPD_NONE, pin);
    }
}

/* ============================================================================
 * 4. GD32F350 USBFS DWC2 底层初始化与 320-word FIFO 分配
 *    RX = 128w, TX0 = 32w, TX1 (JTAG 0x81) = 80w, TX2 (DAP 0x82) = 80w, TX3 = 0w
 *    总计: 128 + 32 + 80 + 80 = 320 words (1,280 B 精确满额)
 * ============================================================================ */
void dwc2_get_user_params(uint32_t reg_base, struct dwc2_user_params *params)
{
    extern uint32_t usbd_get_dwc2_gccfg_conf(uint32_t reg_base);
    params->phy_type                  = DWC2_PHY_TYPE_PARAM_FS;
    params->device_dma_enable         = false;
    params->device_dma_desc_enable    = false;
    params->device_rx_fifo_size       = 128;
    params->device_tx_fifo_size[0]    = 32;
    params->device_tx_fifo_size[1]    = 80;
    params->device_tx_fifo_size[2]    = 80;
    params->device_tx_fifo_size[3]    = 0;
    params->device_gccfg              = usbd_get_dwc2_gccfg_conf(reg_base);
    params->total_fifo_size           = 320;
}

void usb_dc_low_level_init(uint8_t busid)
{
    (void)busid;
    /* 96 MHz PLL / 2 = 48 MHz USBFS 时钟 */
    rcu_usbfs_clock_config(RCU_USBFS_CKPLL_DIV2);
    rcu_periph_clock_enable(RCU_USBFS);
    /* PA11/PA12 保持复位浮空态，不要配置为 AF */
    nvic_priority_group_set(NVIC_PRIGROUP_PRE2_SUB2);
    nvic_irq_enable(USBFS_IRQn, 1, 0);
}

void usb_dc_low_level_deinit(uint8_t busid)
{
    (void)busid;
    nvic_irq_disable(USBFS_IRQn);
    rcu_periph_clock_disable(RCU_USBFS);
}

void USBFS_IRQHandler(void)
{
    extern void USBD_IRQHandler(uint8_t busid);
    USBD_IRQHandler(0);
}

void APP_2_IAP(void)
{
    NVIC_SystemReset();
    while (1) {
    }
}

/* ============================================================================
 * 5. Cortex-M4 异常向量桩
 * ============================================================================ */
void NMI_Handler(void)        {}
void HardFault_Handler(void)  { while (1) {} }
void MemManage_Handler(void)  { while (1) {} }
void BusFault_Handler(void)   { while (1) {} }
void UsageFault_Handler(void) { while (1) {} }
void SVC_Handler(void)        {}
void DebugMon_Handler(void)   {}
void PendSV_Handler(void)     {}

/* ============================================================================
 * 6. 主入口: FT2232H MPSSE JTAG (PA4~PA7) + WinUSB CMSIS-DAP v2 (PB5~PB7)
 * ============================================================================ */
extern volatile int m_state;
extern void ftdi_poll_pending_ctrl(void);
extern void ftdi_poll_extra_intf(void);
extern void ftdi_poll_pending_reset(void);

int main(void)
{
    SystemCoreClockUpdate();
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_SPI0);

    reset_timer();
    led_status_init();
    jtag_setup();

    ftdev_init();
    usb_dc_user_init(0, USBFS_REG_BASE);
    m_state = MPSSE_IDLE;

    while (1) {
        ftdi_poll_pending_ctrl();
        ftdi_poll_extra_intf();
        soft_timer_task();
        led_status_task(time_ms);
        ftdi_timer_handle();
        jtag_handle();
        ftdi_poll_pending_reset();
    }
}
