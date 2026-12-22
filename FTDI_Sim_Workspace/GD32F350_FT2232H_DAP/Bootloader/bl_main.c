#include "bl_iap.h"

/* Fixed Bootloader V2.1.1 metadata at 0x08004FC0 (identical address & layout to CH32V30x) */
const bl_info_t g_bl_info __attribute__((section(".bl_info"), used)) = {
    .magic     = BL_INFO_MAGIC,
    .ver_major = BL_VER_MAJOR,
    .ver_minor = BL_VER_MINOR,
    .ver_patch = BL_VER_PATCH,
    .flags     = 0x00U, /* BTN_ENABLE = 0 */
    .app_base  = USER_FLASH_BASE,
    .flash_end = USER_FLASH_END,
    .name      = "XLINK-GD32-BL",
};

/* Required by CherryUSB usb_dc_dwc2.c */
volatile uint32_t g_ms_tick = 0U;
static volatile uint32_t s_bl_ms = 0U;

void SysTick_Handler(void)
{
    s_bl_ms++;
    g_ms_tick = s_bl_ms;
}

static void bl_delay_ms(uint32_t ms)
{
    uint32_t start = s_bl_ms;
    while ((uint32_t)(s_bl_ms - start) < ms) {
        __NOP();
    }
}

/* Status LED on PB0 (active-high, matches GD32F350 App) */
static void bl_led_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);
    gpio_mode_set(GPIOB, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO_PIN_0);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_10MHZ, GPIO_PIN_0);
    GPIO_BC(GPIOB) = GPIO_PIN_0;
}

static void bl_led_set(uint8_t on)
{
    if (on) {
        GPIO_BOP(GPIOB) = GPIO_PIN_0;
    } else {
        GPIO_BC(GPIOB) = GPIO_PIN_0;
    }
}

void bl_fwdgt_reload(void)
{
    FWDGT_CTL = FWDGT_KEY_RELOAD;
}

/* Armor A: ~12.8s FWDGT (IRC40K / 128 = 312.5 Hz, RLD = 3999; ~8.5s at worst-case 60 kHz) */
static void bl_start_fwdgt_armor_a(void)
{
    DBG_CTL0 |= DBG_CTL0_FWDGT_HOLD;

    RCU_RSTSCK |= RCU_RSTSCK_IRC40KEN;
    for (volatile uint32_t t = 0U; t < 200000U; t++) {
        if ((RCU_RSTSCK & RCU_RSTSCK_IRC40KSTB) != 0U) {
            break;
        }
    }

    FWDGT_CTL = FWDGT_WRITEACCESS_ENABLE;
    for (volatile uint32_t t = 0U; t < 200000U; t++) {
        if ((FWDGT_STAT & FWDGT_STAT_PUD) == 0U) break;
    }
    FWDGT_PSC = FWDGT_PSC_DIV128;
    for (volatile uint32_t t = 0U; t < 200000U; t++) {
        if ((FWDGT_STAT & FWDGT_STAT_RUD) == 0U) break;
    }
    FWDGT_RLD = 3999U;
    for (volatile uint32_t t = 0U; t < 200000U; t++) {
        if ((FWDGT_STAT & (FWDGT_STAT_PUD | FWDGT_STAT_RUD)) == 0U) break;
    }
    FWDGT_CTL = FWDGT_KEY_RELOAD;
    FWDGT_CTL = FWDGT_KEY_ENABLE;
}

/* Cortex-M4 App vector table sanity check */
static int bl_is_app_valid(void)
{
    uint32_t app_sp    = *(const volatile uint32_t *)(USER_FLASH_BASE + 0U);
    uint32_t app_reset = *(const volatile uint32_t *)(USER_FLASH_BASE + 4U);

    if ((app_sp < (GD32_SRAM_BASE + 0x400U)) || (app_sp > GD32_SRAM_END) || ((app_sp & 0x3U) != 0U)) {
        return 0;
    }
    if ((app_reset < USER_FLASH_BASE) || (app_reset >= USER_FLASH_END) || ((app_reset & 0x1U) == 0U)) {
        return 0;
    }
    return 1;
}

static void bl_jump_to_app(uint8_t usb_was_active)
{
    if (usb_was_active) {
        bl_usb_deinit();
        bl_delay_ms(50U);
    }

    bl_led_set(0U);

    __disable_irq();

    /* Stop SysTick and clear all NVIC interrupts */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
    for (uint32_t i = 0U; i < 3U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    /* Arm Armor A watchdog before handing over to App */
    bl_start_fwdgt_armor_a();

    uint32_t app_sp    = *(const volatile uint32_t *)(USER_FLASH_BASE + 0U);
    uint32_t app_reset = *(const volatile uint32_t *)(USER_FLASH_BASE + 4U);
    void (*app_entry)(void) = (void (*)(void))app_reset;

    SCB->VTOR = USER_FLASH_BASE;
    __DSB();
    __ISB();

    __set_MSP(app_sp);
    __enable_irq();
    app_entry();

    while (1) {
        __NOP();
    }
}

/* Fault handlers reset cleanly back into Bootloader */
static inline void bl_fault_reset(void)
{
    __disable_irq();
    SCB->AIRCR = (0x5FAUL << 16) | (1UL << 2);
    __DSB();
    while (1) {}
}

void NMI_Handler(void)        { bl_fault_reset(); }
void HardFault_Handler(void)  { bl_fault_reset(); }
void MemManage_Handler(void)  { bl_fault_reset(); }
void BusFault_Handler(void)   { bl_fault_reset(); }
void UsageFault_Handler(void) { bl_fault_reset(); }
void SVC_Handler(void)        {}
void DebugMon_Handler(void)   {}
void PendSV_Handler(void)     {}

int main(void)
{
    SysTick_Config(SystemCoreClock / 1000U);
    bl_led_init();

    uint16_t bkp_dr1 = bl_bkp_read_dr1();
    uint16_t bkp_dr2 = bl_bkp_read_dr2();

    /* 1. App soft-trigger: one-shot enter Bootloader */
    if (bkp_dr1 == BKP_MAGIC_ENTER_BL) {
        bl_bkp_write_dr1(0x0000U);
        goto enter_iap_mode;
    }

    /* 2. Armor B: interrupted erase/write or failed trial boot -> stay in Bootloader */
    if (bkp_dr2 == BKP_UPGRADE_DIRTY) {
        goto enter_iap_mode;
    }

    /* 3. Valid App + Armor B trial / 3-strike crash guard */
    if (bl_is_app_valid()) {
        if (bkp_dr2 == BKP_UPGRADE_TRIAL) {
            /* One-shot trial: mark DIRTY before jumping; healthy App clears BKP_DR2 after 500 ms */
            bl_bkp_write_dr2(BKP_UPGRADE_DIRTY);
        } else {
            /* 3-strike consecutive crash guard */
            uint16_t cnt = 0U;
            if ((bkp_dr1 & 0xFFF0U) == BKP_BOOT_CNT_BASE) {
                cnt = bkp_dr1 & 0x000FU;
                if (cnt >= BKP_BOOT_CNT_MAX) {
                    bl_bkp_write_dr1(0x0000U);
                    goto enter_iap_mode;
                }
            }
            bl_bkp_write_dr1((uint16_t)(BKP_BOOT_CNT_BASE | (cnt + 1U)));
        }
        bl_jump_to_app(0U);
    }

enter_iap_mode:
    bl_iap_reset_state();
    bl_usb_init();

    uint32_t last_blink_ms = s_bl_ms;
    uint8_t  led_on = 0U;

    while (1) {
        bl_fwdgt_reload();
        bl_usb_poll();

        /* 2 Hz symmetric blink (250 ms ON / 250 ms OFF) indicates IAP mode */
        if ((uint32_t)(s_bl_ms - last_blink_ms) >= 250U) {
            last_blink_ms = s_bl_ms;
            led_on = (uint8_t)!led_on;
            bl_led_set(led_on);
        }

        if (g_iap_end_flag && bl_is_app_valid()) {
            /* Wait 60 ms for USB bus idle, arm trial guard, then jump to new App */
            uint32_t wait_start = s_bl_ms;
            while ((uint32_t)(s_bl_ms - wait_start) < 60U) {
                bl_fwdgt_reload();
                bl_usb_poll();
            }
            bl_bkp_write_dr2(BKP_UPGRADE_DIRTY);
            bl_bkp_write_dr1((uint16_t)(BKP_BOOT_CNT_BASE | 1U));
            bl_jump_to_app(1U);
        }
    }
}
