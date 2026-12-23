#include "main.h"
#include "usb_config.h" // 注意这个里面的配置需要根据实际使用的来调整
/******************************************************************************/
// CherryUSB的USB底层初始化函数，需要用户根据实际情况修改
void usb_dc_low_level_init(void)
{
    RCC_USBCLK48MConfig(RCC_USBCLK48MCLKSource_USBPHY);
    RCC_USBHSPLLCLKConfig(RCC_HSBHSPLLCLKSource_HSE);
    RCC_USBHSConfig(RCC_USBPLL_Div2);
    RCC_USBHSPLLCKREFCLKConfig(RCC_USBHSPLLCKREFCLK_4M);
    RCC_USBHSPHYPLLALIVEcmd(ENABLE);
    Delay_Us(200);

    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, ENABLE);

    #ifndef CONFIG_USB_HS
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_OTG_FS, ENABLE);
    EXTEN->EXTEN_CTR |= EXTEN_USBD_PU_EN;
    NVIC_EnableIRQ(OTG_FS_IRQn);
    #endif
    Delay_Us(10);
}

void usb_dc_low_level_deinit(void)
{
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_ClearPendingIRQ(USBHS_IRQn);
}

void usb_dc_low_level_phy_off(void)
{
    RCC_USBHSPHYPLLALIVEcmd(DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, DISABLE);
}

void usb_dc_low_level_irq_enable(void)
{
    NVIC_ClearPendingIRQ(USBHS_IRQn);
    NVIC_EnableIRQ(USBHS_IRQn);
}