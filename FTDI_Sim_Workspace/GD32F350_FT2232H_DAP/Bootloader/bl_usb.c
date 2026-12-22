#include "bl_iap.h"
#include "usbd_core.h"
#include "usb_dwc2_param.h"
#include <string.h>

#define BL_USBFS_REG_BASE   0x50000000U
#define BL_EP_OUT           0x02U
#define BL_EP_IN            0x82U

/* Device Descriptor (VID=0x4348, PID=0x55E1 — identical to CH32 Bootloader V2.1.1) */
static const uint8_t bl_device_desc[] = {
    0x12, 0x01,
    0x00, 0x02,       /* bcdUSB 2.00 */
    0xFF, 0x80, 0x55, /* Vendor Class / SubClass / Protocol */
    0x40,             /* bMaxPacketSize0 = 64 */
    0x48, 0x43,       /* idVendor  = 0x4348 */
    0xE1, 0x55,       /* idProduct = 0x55E1 */
    0x00, 0x01,       /* bcdDevice = 0x0100 */
    0x01,             /* iManufacturer */
    0x02,             /* iProduct */
    0x00,             /* iSerialNumber */
    0x01              /* bNumConfigurations */
};

/* Configuration Descriptor: 1 Interface, EP2 IN (0x82) + EP2 OUT (0x02), 64 B Bulk */
static const uint8_t bl_config_desc[] = {
    0x09, 0x02, 0x20, 0x00, 0x01, 0x01, 0x00, 0x80, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x02, 0xFF, 0x80, 0x55, 0x00,
    0x07, 0x05, BL_EP_IN,  0x02, 0x40, 0x00, 0x00,
    0x07, 0x05, BL_EP_OUT, 0x02, 0x40, 0x00, 0x00
};

/* WinUSB MS OS 1.0 (WCID) Descriptors — exact GUID match with XLinkStudio WinUsbIapClient */
static const uint8_t bl_os_string_desc[] = {
    0x12, 0x03,
    'M', 0x00, 'S', 0x00, 'F', 0x00, 'T', 0x00, '1', 0x00, '0', 0x00, '0', 0x00,
    0x01, 0x00
};

static const uint8_t bl_winusb_compat_id[] = {
    0x28, 0x00, 0x00, 0x00, 0x00, 0x01, 0x04, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x01,
    'W', 'I', 'N', 'U', 'S', 'B', 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t bl_winusb_properties[] = {
    0x8C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x05, 0x00, 0x01, 0x00,
    0x82, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x28, 0x00,
    'D', 0x00, 'e', 0x00, 'v', 0x00, 'i', 0x00, 'c', 0x00, 'e', 0x00,
    'I', 0x00, 'n', 0x00, 't', 0x00, 'e', 0x00, 'r', 0x00, 'f', 0x00,
    'a', 0x00, 'c', 0x00, 'e', 0x00, 'G', 0x00, 'U', 0x00, 'I', 0x00,
    'D', 0x00, 0x00, 0x00,
    0x4E, 0x00,
    '{', 0x00, 'F', 0x00, '7', 0x00, '1', 0x00, '0', 0x00, 'B', 0x00,
    '0', 0x00, '0', 0x00, '7', 0x00, '-', 0x00, '4', 0x00, '3', 0x00,
    '4', 0x00, '8', 0x00, '-', 0x00, '5', 0x00, '5', 0x00, 'E', 0x00,
    '1', 0x00, '-', 0x00, '9', 0x00, 'A', 0x00, '2', 0x00, 'B', 0x00,
    '-', 0x00, '1', 0x00, 'C', 0x00, '3', 0x00, 'D', 0x00, '5', 0x00,
    'E', 0x00, '7', 0x00, 'F', 0x00, '9', 0x00, '0', 0x00, '1', 0x00,
    '2', 0x00, '}', 0x00, 0x00, 0x00
};

static const uint8_t *const bl_msosv1_props[] = {
    bl_winusb_properties
};

static const struct usb_msosv1_descriptor bl_msosv1_desc = {
    .string               = bl_os_string_desc,
    .vendor_code          = 0x01U,
    .compat_id            = bl_winusb_compat_id,
    .comp_id_property     = (const uint8_t **)bl_msosv1_props,
    .comp_id_property_num = 1U,
};

static const uint8_t *bl_device_desc_cb(uint8_t speed)
{
    (void)speed;
    return bl_device_desc;
}

static const uint8_t *bl_config_desc_cb(uint8_t speed)
{
    (void)speed;
    return bl_config_desc;
}

static const char *bl_string_desc_cb(uint8_t speed, uint8_t index)
{
    (void)speed;
    switch (index) {
    case 0: return "\x09\x04";
    case 1: return "XLink";
    case 2: return "XLink GD32 Bootloader";
    default: return NULL;
    }
}

static const struct usb_descriptor bl_usb_descriptors = {
    .device_descriptor_callback       = bl_device_desc_cb,
    .config_descriptor_callback       = bl_config_desc_cb,
    .string_descriptor_callback       = bl_string_desc_cb,
    .msosv1_descriptor                = &bl_msosv1_desc,
};

/* Buffers & ISR-to-main-loop handoff */
static uint8_t  s_ep2_rx_buf[USBD_IAP_PACKET_SIZE] __attribute__((aligned(4)));
static uint8_t  s_ep2_tx_buf[USBD_IAP_PACKET_SIZE] __attribute__((aligned(4)));
static volatile uint32_t s_rx_pending_len = 0U;
static volatile uint8_t  s_rx_pending     = 0U;
static volatile uint8_t  s_tx_busy        = 0U;
static volatile uint8_t  s_rearm_rx       = 0U;

static void bl_ep2_out_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid;
    (void)ep;
    if (nbytes == 0U) {
        usbd_ep_start_read(0U, BL_EP_OUT, s_ep2_rx_buf, USBD_IAP_PACKET_SIZE);
        return;
    }
    s_rx_pending_len = (nbytes > USBD_IAP_PACKET_SIZE) ? USBD_IAP_PACKET_SIZE : nbytes;
    s_rx_pending     = 1U;
    /* Do NOT re-arm OUT until main loop completes FMC write and IN reply -> natural NAK flow control */
}

static void bl_ep2_in_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid;
    (void)ep;
    (void)nbytes;
    s_tx_busy  = 0U;
    s_rearm_rx = 1U;
}

static struct usbd_interface s_bl_intf;
static struct usbd_endpoint s_bl_ep_out = {
    .ep_addr = BL_EP_OUT,
    .ep_cb   = bl_ep2_out_cb,
};
static struct usbd_endpoint s_bl_ep_in = {
    .ep_addr = BL_EP_IN,
    .ep_cb   = bl_ep2_in_cb,
};

static void bl_usbd_event_handler(uint8_t busid, uint8_t event)
{
    switch (event) {
    case USBD_EVENT_RESET:
        s_rx_pending = 0U;
        s_tx_busy    = 0U;
        s_rearm_rx   = 0U;
        break;
    case USBD_EVENT_CONFIGURED:
        s_rx_pending = 0U;
        s_tx_busy    = 0U;
        s_rearm_rx   = 0U;
        usbd_ep_start_read(busid, BL_EP_OUT, s_ep2_rx_buf, USBD_IAP_PACKET_SIZE);
        break;
    default:
        break;
    }
}

/* DWC2 FIFO: RX=128w, TX0=32w, TX1=0w, TX2=160w, TX3=0w = 320 words */
void dwc2_get_user_params(uint32_t reg_base, struct dwc2_user_params *params)
{
    extern uint32_t usbd_get_dwc2_gccfg_conf(uint32_t reg_base);
    params->phy_type               = DWC2_PHY_TYPE_PARAM_FS;
    params->device_dma_enable      = false;
    params->device_dma_desc_enable = false;
    params->device_rx_fifo_size    = 128;
    params->device_tx_fifo_size[0] = 32;
    params->device_tx_fifo_size[1] = 0;
    params->device_tx_fifo_size[2] = 160;
    params->device_tx_fifo_size[3] = 0;
    params->device_gccfg           = usbd_get_dwc2_gccfg_conf(reg_base);
    params->total_fifo_size        = 320;
}

void usb_dc_low_level_init(uint8_t busid)
{
    (void)busid;
    /* Bootloader runs at 96 MHz PLL (from SystemInit) -> DIV2 = exact 48.000 MHz USBFS */
    rcu_usbfs_clock_config(RCU_USBFS_CKPLL_DIV2);
    rcu_periph_clock_enable(RCU_USBFS);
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
    USBD_IRQHandler(0U);
}

void bl_usb_init(void)
{
    memset(&s_bl_intf, 0, sizeof(s_bl_intf));
    usbd_desc_register(0U, &bl_usb_descriptors);
    usbd_add_interface(0U, &s_bl_intf);
    usbd_add_endpoint(0U, &s_bl_ep_out);
    usbd_add_endpoint(0U, &s_bl_ep_in);
    usbd_initialize(0U, BL_USBFS_REG_BASE, bl_usbd_event_handler);
}

void bl_usb_deinit(void)
{
    usbd_deinitialize(0U);
    RCU_AHBRST |= RCU_AHBRST_USBFSRST;
    RCU_AHBRST &= ~RCU_AHBRST_USBFSRST;
}

void bl_usb_poll(void)
{
    if (s_rearm_rx) {
        s_rearm_rx = 0U;
        usbd_ep_start_read(0U, BL_EP_OUT, s_ep2_rx_buf, USBD_IAP_PACKET_SIZE);
    }

    if (s_rx_pending && !s_tx_busy) {
        uint32_t rx_len = s_rx_pending_len;
        uint32_t tx_len = 0U;
        s_rx_pending = 0U;

        (void)bl_iap_process(s_ep2_rx_buf, rx_len, s_ep2_tx_buf, &tx_len);
        if (tx_len > 0U) {
            s_tx_busy = 1U;
            if (usbd_ep_start_write(0U, BL_EP_IN, s_ep2_tx_buf, tx_len) != 0) {
                s_tx_busy  = 0U;
                s_rearm_rx = 1U;
            }
        } else {
            /* CMD_IAP_END: no IN packet, re-arm OUT just in case host queries again */
            usbd_ep_start_read(0U, BL_EP_OUT, s_ep2_rx_buf, USBD_IAP_PACKET_SIZE);
        }
    }
}
