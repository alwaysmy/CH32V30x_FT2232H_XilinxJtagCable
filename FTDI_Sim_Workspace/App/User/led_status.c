#include "led_status.h"
#include "board_cfg.h"

#if LED_STATUS_ENABLE

static uint8_t  s_usb_configured = 0;
static uint64_t s_activity_until_ms = 0;
static uint64_t s_error_until_ms = 0;
static uint64_t s_last_now_ms = 0;

static inline void led_hw_write(uint8_t on)
{
#if LED_ACTIVE_HIGH
    if (on) {
        LED_GPIO_PORT->BSHR = LED_GPIO_PIN;
    } else {
        LED_GPIO_PORT->BCR = LED_GPIO_PIN;
    }
#else
    if (on) {
        LED_GPIO_PORT->BCR = LED_GPIO_PIN;
    } else {
        LED_GPIO_PORT->BSHR = LED_GPIO_PIN;
    }
#endif
}

void led_status_init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    RCC_APB2PeriphClockCmd(LED_GPIO_RCC, ENABLE);
    GPIO_InitStructure.GPIO_Pin   = LED_GPIO_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(LED_GPIO_PORT, &GPIO_InitStructure);
    led_hw_write(0);
}

void led_set_configured(uint8_t configured)
{
    s_usb_configured = configured ? 1U : 0U;
}

void led_notify_activity(void)
{
    s_activity_until_ms = s_last_now_ms + 120U;
}

void led_notify_error(void)
{
    s_error_until_ms = s_last_now_ms + 1200U;
}

void led_status_task(uint64_t now_ms)
{
    uint32_t now32 = (uint32_t)now_ms;
    s_last_now_ms = now_ms;

    /* 1. 错误状态优先：快速双闪 (80ms亮-80ms灭-80ms亮-360ms灭, 周期600ms) */
    if (now_ms < s_error_until_ms) {
        uint32_t phase = now32 % 600U;
        uint8_t on = (phase < 80U) || (phase >= 160U && phase < 240U);
        led_hw_write(on);
        return;
    }

    /* 2. 未枚举/挂起状态：1 Hz 慢闪 (500ms 亮 / 500ms 灭) */
    if (!s_usb_configured) {
        led_hw_write(((now32 / 500U) & 1U) == 0U);
        return;
    }

    /* 3. JTAG/UART 收发活动：40 ms 周期高频快闪 */
    if (now_ms < s_activity_until_ms) {
        led_hw_write(((now32 / 40U) & 1U) == 0U);
        return;
    }

    /* 4. 已枚举空闲就绪：常亮 */
    led_hw_write(1U);
}

#else

void led_status_init(void) {}
void led_set_configured(uint8_t configured) { (void)configured; }
void led_notify_activity(void) {}
void led_notify_error(void) {}
void led_status_task(uint64_t now_ms) { (void)now_ms; }

#endif
