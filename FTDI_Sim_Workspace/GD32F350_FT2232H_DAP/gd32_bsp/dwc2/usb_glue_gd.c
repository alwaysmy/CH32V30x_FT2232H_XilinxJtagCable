/*
 * Copyright (c) 2024, sakumisu
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "usb_config.h"
#include "stdint.h"
#include "stdbool.h"
#include "usb_dwc2_reg.h"
#include "usb_dwc2_param.h"

#if CONFIG_USBDEV_EP_NUM != 4 && CONFIG_USBDEV_EP_NUM != 6
#error "gd32 only has 4 endpoints for pa11/pa12 and 6 endpoints for pb14/pb15"
#endif

/* you can find this config in function:usb_core_init, file:drv_usb_core.c, for example:
 *
 *  usb_regs->gr->GCCFG |= GCCFG_PWRON | GCCFG_VBUSACEN | GCCFG_VBUSBCEN;
 *
 */

extern uint32_t SystemCoreClock;

uint32_t usbd_get_dwc2_gccfg_conf(uint32_t reg_base)
{
    (void)reg_base;
#ifdef CONFIG_USB_HS
    return 0;
#else
    /* GCCFG_PWRON | GCCFG_VBUSACEN | GCCFG_VBUSBCEN | GCCFG_VBUSIG */
    return ((1U << 16) | (1U << 18) | (1U << 19) | (1U << 21));
#endif
}

uint32_t usbh_get_dwc2_gccfg_conf(uint32_t reg_base)
{
    (void)reg_base;
#ifdef CONFIG_USB_HS
    return 0;
#else
    /* GCCFG_PWRON | GCCFG_VBUSACEN | GCCFG_VBUSBCEN | GCCFG_VBUSIG */
    return ((1U << 16) | (1U << 18) | (1U << 19) | (1U << 21));
#endif
}

void usbd_dwc2_delay_ms(uint8_t ms)
{
    uint32_t count = (SystemCoreClock / 4000U) * (uint32_t)ms;
    while (count--) {
        __asm volatile("nop");
    }
}

uint32_t usbd_dwc2_get_system_clock(void)
{
    return SystemCoreClock;
}

/* GD32 USBFS (DWC2) FIFO total capacity is 320 words (1.25 KB, USBFS_MAX_FIFO_WORDLEN).
 * Default layout allocates RX=128w, TX0=64w, TX1=112w (7x64B burst depth), TX3=16w (CDC INT EP),
 * totaling 320 words. Override with a strong definition if your class uses a different EP map. */
__attribute__((weak)) void dwc2_get_user_params(uint32_t reg_base, struct dwc2_user_params *params)
{
    params->phy_type = DWC2_PHY_TYPE_PARAM_FS;
    params->device_dma_enable = false;
    params->device_dma_desc_enable = false;

    /* Rx FIFO size: 128 words (512 bytes) */
    params->device_rx_fifo_size = 128;

    /* Tx FIFO size */
    params->device_tx_fifo_size[0] = 64;
    params->device_tx_fifo_size[1] = 112;
    params->device_tx_fifo_size[3] = 16;

    for (int i = 2; i < MAX_EPS_CHANNELS; i++) {
        if (i != 3) {
            params->device_tx_fifo_size[i] = 0;
        }
    }

    params->device_gccfg = usbd_get_dwc2_gccfg_conf(reg_base);
    params->host_gccfg = usbh_get_dwc2_gccfg_conf(reg_base);
    params->total_fifo_size = 320;
}
