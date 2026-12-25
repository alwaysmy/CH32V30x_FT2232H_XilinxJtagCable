

#include "main.h"
#include "board_cfg.h"
#include "led_status.h"

#include "usbd_core.h"
#ifdef FTDI_EXTRA_INTF_HID
#include "usbd_hid.h"
#endif
#include "cdc_uart.h"
#include "ftdi.h"
#include "usbd_ftdi.h"
#include "ftdi_mpsse.h"
#include "flash.h"
#include "iap.h"

extern void soft_timer_task(void);


// #define USBD_LANGID_STRING 1033

/*!< endpoint address (FTDI_SWAP_PORT_AB=1 对换 Port A=UART / Port B=JTAG) */
#if defined(FTDI_SWAP_PORT_AB) && (FTDI_SWAP_PORT_AB == 1) && (FTDI_DEV != FT232H)
#define UART_IN_EP  0x81
#define UART_OUT_EP 0x02
#define UART_INTF   0
#define JTAG_IN_EP  0x83
#define JTAG_OUT_EP 0x04
#define JTAG_INTF   1
#else
#define JTAG_IN_EP  0x81
#define JTAG_OUT_EP 0x02
#define JTAG_INTF   0
#define UART_IN_EP  0x83
#define UART_OUT_EP 0x04
#define UART_INTF   1
#endif
#define JTAG_INTERFACE_SIZE (9 + 7 + 7)
#define UART_INTERFACE_SIZE (9 + 7 + 7)

#if defined(FTDI_EXTRA_INTF_HID) && (FTDI_DEV != FT232H)
/* Interface 2: Custom Vendor HID (CMSIS-DAP v1 compatible 64B Interrupt IN/OUT) */
#define EXTRA_IN_EP          0x85
#define EXTRA_OUT_EP         0x05
#define EXTRA_INTF           2
#define HID_EP_MPS           64
#define HID_REPORT_DESC_SIZE 27
#define EXTRA_INTERFACE_SIZE (9 + 9 + 7 + 7)
#define EXTRA_DESC_BLOCK(hs_or_fs_mps, hid_interval) \
	, USB_INTERFACE_DESCRIPTOR_INIT(EXTRA_INTF, 0, 2, 0x03, 0x00, 0x00, 5), \
	0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, HID_REPORT_DESC_SIZE, 0x00, \
	USB_ENDPOINT_DESCRIPTOR_INIT(EXTRA_IN_EP,  USB_ENDPOINT_TYPE_INTERRUPT, HID_EP_MPS, hid_interval), \
	USB_ENDPOINT_DESCRIPTOR_INIT(EXTRA_OUT_EP, USB_ENDPOINT_TYPE_INTERRUPT, HID_EP_MPS, hid_interval)
#elif defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
/* Interface 2: Vendor-Specific Bulk + MS OS 2.0 WinUSB (CMSIS-DAP v2 ready) */
#define EXTRA_IN_EP          0x85
#define EXTRA_OUT_EP         0x05
#define EXTRA_INTF           2
#define WINUSB_VENDOR_CODE   0x20
#define EXTRA_INTERFACE_SIZE (9 + 7 + 7)
#define EXTRA_DESC_BLOCK(hs_or_fs_mps, hid_interval) \
	, USB_INTERFACE_DESCRIPTOR_INIT(EXTRA_INTF, 0, 2, 0xFF, 0x00, 0x00, 5), \
	USB_ENDPOINT_DESCRIPTOR_INIT(EXTRA_OUT_EP, USB_ENDPOINT_TYPE_BULK, hs_or_fs_mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(EXTRA_IN_EP,  USB_ENDPOINT_TYPE_BULK, hs_or_fs_mps, 0x00)
#else
#define EXTRA_INTERFACE_SIZE 0
#define EXTRA_DESC_BLOCK(hs_or_fs_mps, hid_interval)
#endif

// #define STRING_DESC_LINES 4  //这个根据描述符行数来调整 //没用上，用函数去数了

#if FTDI_DEV==FT232H
	//TODO:我记得之前可以让驱动识别FT232的同时加第二个interface的，现在会报错不匹配，先关掉吧,应该也不影响用2232开另一个端点
	#define INTF_NUM        1
	#define USB_CONFIG_SIZE (9 + JTAG_INTERFACE_SIZE)
#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
	#if defined(FTDI_EXTRA_INTF_HID) || defined(FTDI_EXTRA_INTF_WINUSB)
		#define INTF_NUM        3
	#else
		#define INTF_NUM        2
	#endif
	#define USB_CONFIG_SIZE (9 + JTAG_INTERFACE_SIZE + UART_INTERFACE_SIZE + EXTRA_INTERFACE_SIZE)
#endif


// #define USB_PACKET_SIZE CONFIG_USBDEV_MSC_MAX_BUFSIZE

// #define JTAG_OUT_SIZE  USB_PACKET_SIZE
// #define JTAG_IN_SIZE   USB_PACKET_SIZE*8 
/* OUT 必须严格按单包 MPS(512B/64B) 挂读，否则整包边界会死等下一包；IN 使用 2×1024B 乒乓双缓冲 */
#define JTAG_OUT_SIZE     USB_PACKET_SIZE
#define JTAG_IN_BUF_SIZE  1024
/*--------------------------------用户定义描述符开始--------------------------*/
#if defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
#define FTDI_BCD_USB USB_2_1
#else
#define FTDI_BCD_USB USB_2_0
#endif

static const uint8_t device_descriptor[] = {
    USB_DEVICE_DESCRIPTOR_INIT(FTDI_BCD_USB, 0x00, 0x00, 0x00, USBD_VID, USBD_PID, USBD_BCDD, 0x01),//0x900是232H,这里程序实际上应该有问题，如果是232H,驱动只会加载一个端口，pid需要修改为6014,这里bcdDevice应该是0x700否则认为FT2232D，0x400还是2232D,0x600是232R
};

#if defined(FTDI_SWAP_PORT_AB) && (FTDI_SWAP_PORT_AB == 1) && (FTDI_DEV != FT232H)
#define PORT_AB_DESC_BLOCK(mps) \
	/* Interface 0 : UART (Port A) */ \
	USB_INTERFACE_DESCRIPTOR_INIT(UART_INTF, 0, 2, 0xFF, 0xFF, 0xFF, 4), \
	USB_ENDPOINT_DESCRIPTOR_INIT(UART_IN_EP,  USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(UART_OUT_EP, USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	/* Interface 1 : JTAG/MPSSE (Port B) */ \
	USB_INTERFACE_DESCRIPTOR_INIT(JTAG_INTF, 0, 2, 0xFF, 0xFF, 0xFF, 2), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_IN_EP,  USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_OUT_EP, USB_ENDPOINT_TYPE_BULK, mps, 0x00)
#elif (FTDI_DEV == FT2232H) || (FTDI_DEV == FT4232H)
#define PORT_AB_DESC_BLOCK(mps) \
	/* Interface 0 : JTAG/MPSSE (Port A) */ \
	USB_INTERFACE_DESCRIPTOR_INIT(JTAG_INTF, 0, 2, 0xFF, 0xFF, 0xFF, 2), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_IN_EP,  USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_OUT_EP, USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	/* Interface 1 : UART (Port B) */ \
	USB_INTERFACE_DESCRIPTOR_INIT(UART_INTF, 0, 2, 0xFF, 0xFF, 0xFF, 4), \
	USB_ENDPOINT_DESCRIPTOR_INIT(UART_IN_EP,  USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(UART_OUT_EP, USB_ENDPOINT_TYPE_BULK, mps, 0x00)
#else
#define PORT_AB_DESC_BLOCK(mps) \
	/* Interface 0 : JTAG/MPSSE (FT232H) */ \
	USB_INTERFACE_DESCRIPTOR_INIT(JTAG_INTF, 0, 2, 0xFF, 0xFF, 0xFF, 2), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_IN_EP,  USB_ENDPOINT_TYPE_BULK, mps, 0x00), \
	USB_ENDPOINT_DESCRIPTOR_INIT(JTAG_OUT_EP, USB_ENDPOINT_TYPE_BULK, mps, 0x00)
#endif

static const uint8_t hs_config_descriptor[] = {
	USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE, INTF_NUM, 1, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
	PORT_AB_DESC_BLOCK(USB_HS_PACKET_SIZE)
	EXTRA_DESC_BLOCK(USB_HS_PACKET_SIZE, 0x04)
};

static const uint8_t fs_config_descriptor[] = {
	USB_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE, INTF_NUM, 1, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
	PORT_AB_DESC_BLOCK(USB_FS_PACKET_SIZE)
	EXTRA_DESC_BLOCK(USB_FS_PACKET_SIZE, 0x01)
};

static const uint8_t hs_other_speed_descriptor[] = {
	USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE, INTF_NUM, 1, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
	PORT_AB_DESC_BLOCK(USB_FS_PACKET_SIZE)
	EXTRA_DESC_BLOCK(USB_FS_PACKET_SIZE, 0x01)
};

static const uint8_t fs_other_speed_descriptor[] = {
	USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(USB_CONFIG_SIZE, INTF_NUM, 1, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
	PORT_AB_DESC_BLOCK(USB_HS_PACKET_SIZE)
	EXTRA_DESC_BLOCK(USB_HS_PACKET_SIZE, 0x04)
};

static const uint8_t device_quality_descriptor[] = {
    ///////////////////////////////////////
    /// device qualifier descriptor
    ///////////////////////////////////////
    0x0a,
    USB_DESCRIPTOR_TYPE_DEVICE_QUALIFIER,
    0x00,
    0x02,
    0x00,
    0x00,
    0x00,
    0x40,
    0x01,
    0x00,
}; //0x0a, USB_DESCRIPTOR_TYPE_DEVICE_QUALIFIER, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x01, 0x00,

#if defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
#define MSOSV2_DESC_LEN 178U

static const uint8_t winusb_msosv2_desc[MSOSV2_DESC_LEN] = {
    /* MS OS 2.0 Descriptor Set Header (10 bytes) */
    0x0A, 0x00,
    0x00, 0x00,
    0x00, 0x00, 0x03, 0x06, /* Windows 8.1+ (0x06030000) */
    WBVAL(MSOSV2_DESC_LEN),

    /* Configuration Subset Header (8 bytes, bConfigurationValue is 0-based!) */
    0x08, 0x00,
    0x01, 0x00,
    0x00, 0x00,
    WBVAL(MSOSV2_DESC_LEN - 10U),

    /* Function Subset Header (8 bytes, MI_02 only -> leaves MI_00/MI_01 for FTDI) */
    0x08, 0x00,
    0x02, 0x00,
    EXTRA_INTF, 0x00,
    WBVAL(MSOSV2_DESC_LEN - 18U),

    /* MS OS 2.0 Compatible ID Descriptor (20 bytes) */
    0x14, 0x00,
    0x03, 0x00,
    'W', 'I', 'N', 'U', 'S', 'B', 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

    /* MS OS 2.0 Registry Property Descriptor: DeviceInterfaceGUIDs (132 bytes, CMSIS-DAP v2 GUID) */
    0x84, 0x00,
    0x04, 0x00,
    0x07, 0x00, /* REG_MULTI_SZ */
    0x2A, 0x00, /* Name length: 42 bytes */
    'D', 0, 'e', 0, 'v', 0, 'i', 0, 'c', 0, 'e', 0, 'I', 0, 'n', 0,
    't', 0, 'e', 0, 'r', 0, 'f', 0, 'a', 0, 'c', 0, 'e', 0, 'G', 0,
    'U', 0, 'I', 0, 'D', 0, 's', 0, 0, 0,
    0x50, 0x00, /* Data length: 80 bytes */
    '{', 0, 'C', 0, 'D', 0, 'B', 0, '3', 0, 'B', 0, '5', 0, 'A', 0,
    'D', 0, '-', 0, '2', 0, '9', 0, '3', 0, 'B', 0, '-', 0, '4', 0,
    '6', 0, '6', 0, '3', 0, '-', 0, 'A', 0, 'A', 0, '3', 0, '6', 0,
    '-', 0, '1', 0, 'A', 0, 'A', 0, 'E', 0, '4', 0, '6', 0, '4', 0,
    '6', 0, '3', 0, '7', 0, '7', 0, '6', 0, '}', 0, 0, 0, 0, 0
};

static const uint8_t winusb_bos_desc[] = {
    /* BOS Header (5 bytes) */
    0x05, 0x0F, 0x21, 0x00, 0x01,
    /* Platform Capability Descriptor: Microsoft OS 2.0 (28 bytes) */
    0x1C, 0x10, 0x05, 0x00,
    0xDF, 0x60, 0xDD, 0xD8, 0x89, 0x45, 0xC7, 0x4C,
    0x9C, 0xD2, 0x65, 0x9D, 0x9E, 0x64, 0x8A, 0x9F,
    0x00, 0x00, 0x03, 0x06,
    WBVAL(MSOSV2_DESC_LEN),
    WINUSB_VENDOR_CODE,
    0x00
};

static const struct usb_msosv2_descriptor ftlink_msosv2_desc = {
    .compat_id = winusb_msosv2_desc,
    .compat_id_len = sizeof(winusb_msosv2_desc),
    .vendor_code = WINUSB_VENDOR_CODE
};

static const struct usb_bos_descriptor ftlink_bos_desc = {
    .string = winusb_bos_desc,
    .string_len = sizeof(winusb_bos_desc)
};
#endif

// 字符串描述符。 注意：不要修改Manufacturer,否则Xilinx Vivado不认设备。
static const char *string_descriptors[] = {
    (const char[]){ 0x09, 0x04 }, /* Langid */
    XLINK_USB_MANUF_STR,          /* Manufacturer (default "Xilinx") */
    XLINK_USB_PROD_STR,           /* Product (default "XLink JTAG") */
	#if defined(FTDI_EXTRA_INTF_HID) && (FTDI_DEV != FT232H)
    "20260405H1",                 /* Serial Number (独立实例避免与 NONE/WINUSB 共享 Windows MI_02 缓存) */
	#elif defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
    "20260405W1",                 /* Serial Number (独立实例避免与 NONE/HID 共享 Windows MI_02 缓存) */
	#else
    "2026040501",                 /* Serial Number (PMODMaster, 避免与旧A7板 2025100501 冲突) */
	#endif
	#if FTDI_DEV==FT232H
		
	#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
	XLINK_USB_UART_STR,           /* Channel B UART */
	#if defined(FTDI_EXTRA_INTF_HID)
	"XLink HID",
	#elif defined(FTDI_EXTRA_INTF_WINUSB)
	XLINK_USB_DAP_STR,            /* Must contain "CMSIS-DAP" for OpenOCD/pyOCD auto-discovery */
	#endif
	#endif

};
/*--------------------------用户定义描述符结束-------------------------------------------------------------*/
static const uint8_t *device_descriptor_callback(uint8_t speed)
{
    return device_descriptor;
}

static const uint8_t *config_descriptor_callback(uint8_t speed)
{
    if (speed == USB_SPEED_HIGH) {
        return hs_config_descriptor;
    }
    return fs_config_descriptor;
}

static const uint8_t *device_quality_descriptor_callback(uint8_t speed)
{
    return device_quality_descriptor;
}

static const uint8_t *other_speed_descriptor_callback(uint8_t speed)
{
    if (speed == USB_SPEED_HIGH) {
        return hs_other_speed_descriptor;
    }
    return fs_other_speed_descriptor;
}

static char g_usb_serial_str[16] = "2026040501";
static uint32_t g_uid_hash32 = 0;

uint32_t ftdi_uid_hash32(void)
{
    return g_uid_hash32;
}

static void ftdi_serial_init(void)
{
    /* CH32V30x 96-bit 硬件唯一 ID (ESIG_UNIID1..3) */
    uint32_t u0 = *(volatile uint32_t *)0x1FFFF7E8U;
    uint32_t u1 = *(volatile uint32_t *)0x1FFFF7ECU;
    uint32_t u2 = *(volatile uint32_t *)0x1FFFF7F0U;
    uint32_t h  = 2166136261U;
    const uint32_t words[3] = { u0, u1, u2 };
    for (int i = 0; i < 3; i++) {
        uint32_t w = words[i];
        for (int b = 0; b < 4; b++) {
            h ^= (w & 0xFFU);
            h *= 16777619U;
            w >>= 8;
        }
    }
    g_uid_hash32 = h;

#if defined(FTDI_UID_SERIAL) && (FTDI_UID_SERIAL == 1)
    static const char hex[] = "0123456789ABCDEF";
    char sn6[7];
    for (int i = 0; i < 6; i++) {
        sn6[i] = hex[(h >> ((5 - i) * 4)) & 0x0FU];
    }
    sn6[6] = '\0';

    g_usb_serial_str[0] = XLINK_USB_SN_PREFIX[0];
    g_usb_serial_str[1] = XLINK_USB_SN_PREFIX[1];
    memcpy(&g_usb_serial_str[2], sn6, 6);
#if defined(FTDI_EXTRA_INTF_HID) && (FTDI_DEV != FT232H)
    g_usb_serial_str[8] = 'H';
    g_usb_serial_str[9] = '\0';
#elif defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
    g_usb_serial_str[8] = 'W';
    g_usb_serial_str[9] = '\0';
#else
    g_usb_serial_str[8] = '\0';
#endif
    ftdi_eeprom_init(sn6);
#else
    strncpy(g_usb_serial_str, string_descriptors[3], sizeof(g_usb_serial_str) - 1);
    g_usb_serial_str[sizeof(g_usb_serial_str) - 1] = '\0';
    ftdi_eeprom_init(NULL);
#endif
}

static const char *string_descriptor_callback(uint8_t speed, uint8_t index)
{
	uint8_t descriptor_count = sizeof(string_descriptors) / sizeof(string_descriptors[0]);
    if (index >= descriptor_count) {   
        return NULL;
    }
    if (index == 3U) {
        return g_usb_serial_str;
    }
    return string_descriptors[index];
}

const struct usb_descriptor FTlink_descriptor = {
    .device_descriptor_callback = device_descriptor_callback,
    .config_descriptor_callback = config_descriptor_callback,
    .device_quality_descriptor_callback = device_quality_descriptor_callback,
    .other_speed_descriptor_callback = other_speed_descriptor_callback,
    .string_descriptor_callback = string_descriptor_callback,
#if defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
    .msosv2_descriptor = &ftlink_msosv2_desc,
    .bos_descriptor = &ftlink_bos_desc,
#endif
};



/************************************需要用户修改******************************************/
volatile uint16_t g_usb_mps = USB_PACKET_SIZE;
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t jtag_req_buf[2][JTAG_OUT_SIZE];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t jtag_resp_buf[2][JTAG_IN_BUF_SIZE];
static volatile uint32_t jtag_req_size = 0;
static volatile uint8_t  jtag_out_rx_idx = 0;
static volatile uint8_t  jtag_out_rd_idx = 0;
static volatile uint32_t jtag_out_len[2] = {0, 0};
static volatile uint8_t  jtag_out_full[2] = {0, 0};
static volatile uint32_t jtag_out_pkt_gen[2] = {0, 0};
static volatile uint32_t jtag_out_purge_gen = 0;
static volatile uint8_t  jtag_out_armed = 0;
volatile uint8_t  jtag_fill_idx = 0;
volatile int jtag_resp_size = 2;
volatile int jtag_write_busy = 0;

static void jtag_out_callback(uint8_t busid,uint8_t ep, uint32_t nbytes);
static void jtag_in_callback(uint8_t busid,uint8_t ep, uint32_t nbytes);
int usbd_ftdi_vendor_handler(uint8_t busid,struct usb_setup_packet *setup, uint8_t **data, uint32_t *len);

static struct usbd_endpoint jtag_out_ep = {
	.ep_addr = JTAG_OUT_EP,
	.ep_cb = jtag_out_callback
};

static struct usbd_endpoint jtag_in_ep = {
	.ep_addr = JTAG_IN_EP,
	.ep_cb = jtag_in_callback
};

struct usbd_interface jtag_intf;
// struct usbd_interface jtag_intf = {
// 	.vendor_handler = usbd_ftdi_vendor_handler,
// 	.intf_num = 0
// };

//TODO:这样写会更好
typedef void (*ep_write)(uint8_t busid, const uint8_t ep, uint8_t *data, uint32_t data_len);
typedef void (*ep_read)(uint8_t busid, const uint8_t ep, uint8_t *data, uint32_t data_len);
typedef struct {
	u8 state;
	u8 div; 
	u8 ctrl;
}mpsse;
typedef struct {
	u8 bitmode; // 当前端口的bitmode
	u8 latency_timer;  //当前端口的超时值
	u8 current_time;  //当前端口的运行时间（距离上次超时）
	mpsse mpsse_engine; //当前端口的MPSSE
	struct usbd_endpoint ep_in;
	struct usbd_endpoint ep_out;
	struct usbd_interface ftdi_intf;
	ep_write ep_write;
	ep_read ep_read;
}ftdi_port;


// 下面是现在的写法
typedef struct {
	u8 bitmode;
	u8 latency_timer; //这个值在D2XX Programmer’s Guide说明了范围为2-255//TODO:但是这里处理的时候有个+1,但是个别傻逼程序会发送255，这里会溢出，就还是用16bit
	u64 timeout;
	//TODO:MPSSE状态机状态也应该放在这里面,根据宏定义判断有几个MPSSE
}FTDEV;

FTDEV ftdevs[2];

/* 运行时调试计数器 */
volatile u32 dbg_cnt_flush       = 0;  // jtag_flush_resp 调用
volatile u32 dbg_cnt_flush_to    = 0;  // flush 超时
volatile u32 dbg_cnt_flush_ok    = 0;  // flush 正常完成
volatile u32 dbg_cnt_in_start    = 0;  // usbd_ep_start_write 调用
volatile u32 dbg_cnt_in_fail     = 0;  // usbd_ep_start_write 失败
volatile u32 dbg_cnt_out         = 0;  // jtag_out_callback 触发
volatile u32 dbg_cnt_handle      = 0;  // jtag_handle 执行
volatile u32 dbg_cnt_resp_full   = 0;  // 响应缓冲区满
volatile u32 dbg_cnt_timer_fire  = 0;  // 超时传输触发

/* EP1 IN 硬件寄存器快照（usbd_ep_start_write 后立即捕获） */
volatile u32 dbg_ep1_tx_ctrl = 0;
volatile u32 dbg_ep1_tx_len  = 0;
volatile u32 dbg_ep1_tx_dma  = 0;
volatile u32 dbg_ep1_rx_dma  = 0;
volatile u32 dbg_ep1_max_len = 0;
volatile u32 dbg_endp_config = 0;
volatile u32 dbg_buf_mode    = 0;

/* ISR 内统计计数器（弱定义，便于在干净的 CherryUSB_Fork 下直接链接） */
__attribute__((weak)) volatile uint32_t dbg_cnt_isr_in = 0;
__attribute__((weak)) volatile uint32_t dbg_cnt_isr_out = 0;
#if FTDI_ENABLE_LEGACY_EP0_93_95
static uint8_t dbg_diag_buf[96];       // 诊断请求回复缓冲区
#endif
//TODO:改进列表,参考ftdi_sio.c内的说明
// typedef struct {
// 	//enum ftdi_chip_type chip_type; //不需要动态切换ftdi设备，这里就不定义芯片类型了。
// 	int baud_case;
// 	int custom_divsior;
// 	char prev_status;
// 	char transmit_empty;/* If transmitter is empty or not */
// 	int bitmode;
// 	u8 latency_timer; //这个值在D2XX Programmer’s Guide说明了范围为2-255//TODO:但是这里处理的时候有个+1，不知道会不会溢出。。。得看驱动发出来是多少，得试一下
// 	u64 timeout;
// 	//TODO:MPSSE状态机状态也应该放在这里面,根据宏定义判断有几个MPSSE
// }ftdi_dev;

void ftdev_init()
{
    ftdi_serial_init();

    ftdevs[0].bitmode = 0;  //TODO:这个没用上，目前是写死的
	ftdevs[0].latency_timer = 16;
	ftdevs[0].timeout = 0;

	#if FTDI_DEV==FT232H
	//TODO:我记得之前可以让驱动识别FT232的同时加第二个interface的，现在会报错不匹配，先关掉吧,应该也不影响用2232开另一个端点
	#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
		ftdevs[1].bitmode = 0;  //TODO:这个没用上，目前是写死的		
		ftdevs[1].timeout = 0;
		ftdevs[1].latency_timer = 16;
	#endif
}

/******************************************************************************/

static void jtag_out_start(uint8_t busid)
{
	if (jtag_out_armed || jtag_out_full[jtag_out_rx_idx]) {
		return;
	}
	jtag_out_armed = 1;
	if (usbd_ep_start_read(busid, JTAG_OUT_EP, jtag_req_buf[jtag_out_rx_idx], g_usb_mps) < 0) {
		jtag_out_armed = 0;
	}
}

static void jtag_init(void)
{
	jtag_req_size = 0;
	jtag_out_rx_idx = 0;
	jtag_out_rd_idx = 0;
	jtag_out_len[0] = 0;
	jtag_out_len[1] = 0;
	jtag_out_full[0] = 0;
	jtag_out_full[1] = 0;
	jtag_out_pkt_gen[0] = 0;
	jtag_out_pkt_gen[1] = 0;
	jtag_out_armed = 0;
	jtag_fill_idx = 0;
	*(uint16_t *)&jtag_resp_buf[0][0] = STATUS_WORD;
	*(uint16_t *)&jtag_resp_buf[1][0] = STATUS_WORD;
	jtag_resp_size = 2;
	jtag_write_busy = 0;
}

static void jtag_in_submit(uint8_t busid, uint8_t wait_if_busy)
{
	if (jtag_write_busy) {
		if (!wait_if_busy) {
			return;
		}
		/* 等待上一笔 IN 完成，期间必须推进 soft_timer_task() 与 Ch B UART 轮询 */
		u64 deadline = time_ms + 200;
		while (jtag_write_busy && time_ms < deadline) {
			soft_timer_task();
#if (FTDI_DEV != FT232H)
			cdc_uart_poll(0);
#endif
		}
		if (jtag_write_busy) {
			dbg_cnt_flush_to++;
			/* 主机停止读 IN 时放弃本次填充缓冲，不覆盖正在 DMA 中的缓冲 */
			*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][0] = STATUS_WORD;
			jtag_resp_size = 2;
			return;
		}
	}

	usbhs_irq_mask_fast();
	if (jtag_write_busy) {
		usbhs_irq_unmask_fast();
		return;
	}
	uint8_t tx_idx = jtag_fill_idx;
	int tx_len = jtag_resp_size;

	jtag_write_busy = 1;
	dbg_cnt_in_start++;
	int ret = usbd_ep_start_write(busid, JTAG_IN_EP, jtag_resp_buf[tx_idx], (uint32_t)tx_len);
	if (ret < 0) {
		dbg_cnt_in_fail++;
		jtag_write_busy = 0;
		/* 若缓冲已满且 IN 提交失败（如端点未就绪/复位），丢弃并重置填充游标防止后续写入越界 */
		if (wait_if_busy || jtag_resp_size >= (int)(g_usb_mps * 2U)) {
			*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][0] = STATUS_WORD;
			jtag_resp_size = 2;
		}
		usbhs_irq_unmask_fast();
		return;
	}
	jtag_fill_idx ^= 1;
	*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][0] = STATUS_WORD;
	jtag_resp_size = 2;
	dbg_cnt_flush_ok++;
	usbhs_irq_unmask_fast();

	/* 快照 EP1 IN 硬件寄存器状态 */
	dbg_ep1_tx_ctrl = *(volatile uint8_t  *)(0x40023400 + 0xDE);
	dbg_ep1_tx_len  = *(volatile uint16_t *)(0x40023400 + 0xDC);
	dbg_ep1_tx_dma  = *(volatile uint32_t *)(0x40023400 + 0x5C);
	dbg_ep1_max_len = *(volatile uint16_t *)(0x40023400 + 0x9C);
	dbg_endp_config = *(volatile uint32_t *)(0x40023400 + 0x10);
}

// USB主机发送结束回调函数（JTAG EP 读出结束，Ping-Pong 双缓冲立即启动下一笔接收）
static void jtag_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep;
	dbg_cnt_out++;
	jtag_out_armed = 0;
	if (nbytes == 0) {
		/* OUT ZLP 必须立即重新挂读，防止端点永久失效 */
		jtag_out_start(busid);
		return;
	}
	uint8_t idx = jtag_out_rx_idx;
	jtag_out_len[idx] = nbytes;
	jtag_req_size = nbytes;
	jtag_out_pkt_gen[idx] = jtag_out_purge_gen;
	jtag_out_full[idx] = 1;
	jtag_out_rx_idx = (uint8_t)(idx ^ 1U);
	/* 若另一块缓冲空闲，立即发起下一次 USB OUT 接收，实现与 SPI1 DMA 流水线重叠 */
	if (!jtag_out_full[jtag_out_rx_idx]) {
		jtag_out_start(busid);
	}
}

// USB主机接收结束回调(JTAG EP回传结束)
static void jtag_in_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)busid;
	(void)ep;
	(void)nbytes;
	jtag_write_busy = 0;
	ftdevs[0].timeout = time_ms + ftdevs[0].latency_timer;
}

void jtag_flush_resp(uint8_t busid)
{
	dbg_cnt_flush++;
	jtag_in_submit(busid, 1);
}

void jtag_write(uint8_t byte)
{
	uint32_t mps = g_usb_mps;
	uint32_t mask = mps - 1U;
	// 每到当前 USB 速率包长边界 (HS=512B, FS=64B，均为 2 的幂) 插入 2 字节 FTDI 状态字
	if (((uint32_t)jtag_resp_size & mask) == 0U) {
		*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][jtag_resp_size] = STATUS_WORD;
		jtag_resp_size += 2;
	}
	jtag_resp_buf[jtag_fill_idx][jtag_resp_size] = byte;
	jtag_resp_size += 1;

	if (jtag_resp_size >= (int)(mps * 2U)) {
		dbg_cnt_resp_full++;
		jtag_flush_resp(0);
	}
}

void jtag_write_bulk(const uint8_t *src, int len)
{
	uint32_t mps = g_usb_mps;
	uint32_t mask = mps - 1U;
	while (len > 0) {
		uint32_t off = (uint32_t)jtag_resp_size & mask;
		if (off == 0U) {
			*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][jtag_resp_size] = STATUS_WORD;
			jtag_resp_size += 2;
			off = 2U;
		}
		int pkt_rem = (int)(mps - off);
		int chunk = (len < pkt_rem) ? len : pkt_rem;
		uint8_t *dst = &jtag_resp_buf[jtag_fill_idx][jtag_resp_size];
		if (chunk <= 8) {
			for (int i = 0; i < chunk; i++) {
				dst[i] = src[i];
			}
		} else {
			memcpy(dst, src, (size_t)chunk);
		}
		jtag_resp_size += chunk;
		src += chunk;
		len -= chunk;
		if (jtag_resp_size >= (int)(mps * 2U)) {
			dbg_cnt_resp_full++;
			jtag_flush_resp(0);
		}
	}
}

extern volatile int m_state;
static volatile uint32_t g_usb_session_gen;
int ftdi_jtag_ctrl_pending(void);

void jtag_handle(void)
{
	uint8_t idx = jtag_out_rd_idx;
	if (!jtag_out_full[idx]) {
		if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
			usbhs_irq_mask_fast();
			if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
				jtag_out_start(0);
			}
			usbhs_irq_unmask_fast();
		}
		return;
	}

	uint32_t len;
	uint32_t session_gen;
	usbhs_irq_mask_fast();
	if (ftdi_jtag_ctrl_pending()) {
		usbhs_irq_unmask_fast();
		return;
	}
	idx = jtag_out_rd_idx;
	if (!jtag_out_full[idx]) {
		usbhs_irq_unmask_fast();
		return;
	}
	if (jtag_out_pkt_gen[idx] != jtag_out_purge_gen) {
		jtag_out_full[idx] = 0;
		jtag_out_len[idx] = 0;
		jtag_out_rd_idx = (uint8_t)(idx ^ 1U);
		if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
			jtag_out_start(0);
		}
		usbhs_irq_unmask_fast();
		return;
	}
	len = jtag_out_len[idx];
	session_gen = g_usb_session_gen;
	usbhs_irq_unmask_fast();

	dbg_cnt_handle++;
	if (len > 0) {
		led_notify_activity();
		mpsse_execute(jtag_req_buf[idx], (int)len);
	}

	/* 释放当前缓冲并原子检查是否需立即发起下一次 USB OUT 接收（跨 USB Bus Reset 时不破坏新会话槽位） */
	usbhs_irq_mask_fast();
	if (g_usb_session_gen == session_gen) {
		jtag_out_len[idx] = 0;
		jtag_out_rd_idx = (uint8_t)(idx ^ 1U);
		jtag_out_full[idx] = 0;
		if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
			jtag_out_start(0);
		}
	}
	usbhs_irq_unmask_fast();
}


/******************************************************************************/
void ftdi_timer_handle(void)
{
	if (ftdevs[0].timeout) {
		if (time_ms >= ftdevs[0].timeout) {
			dbg_cnt_timer_fire++;
			ftdevs[0].timeout = 0;
			jtag_in_submit(0, 0);
		}
	}
#if FTDI_DEV==FT232H
	
#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
	if (ftdevs[1].timeout) {
		if (time_ms >= ftdevs[1].timeout) {
			ftdevs[1].timeout = 0;
			cdc_uart_timer_fire(0);
		}
	}
#endif

}

static volatile uint8_t  pending_reset_mode = 0; /* 1: system reset, 2: jump to bootloader */
static volatile u64      pending_reset_deadline = 0;

/* EP0 状态变更控制请求延迟到主循环执行，彻底消除 USB ISR 与主循环 DMA/状态机并发竞态 */
#define CTRL_PEND_JTAG_RESET_SIO  (1U << 0)
#define CTRL_PEND_JTAG_PURGE_RX   (1U << 1)
#define CTRL_PEND_JTAG_PURGE_TX   (1U << 2)
#define CTRL_PEND_JTAG_BITMODE    (1U << 3)
#define CTRL_PEND_UART_RESET_SIO  (1U << 4)
#define CTRL_PEND_UART_PURGE_RX   (1U << 5)
#define CTRL_PEND_UART_PURGE_TX   (1U << 6)
#define CTRL_PEND_UART_BAUD       (1U << 7)
#define CTRL_PEND_UART_DATA       (1U << 8)

static volatile uint32_t pending_ctrl_mask = 0;
static volatile uint8_t  pending_jtag_bitmode = 0;

int ftdi_jtag_ctrl_pending(void)
{
	return (pending_ctrl_mask & (CTRL_PEND_JTAG_RESET_SIO | CTRL_PEND_JTAG_PURGE_TX | CTRL_PEND_JTAG_BITMODE)) != 0;
}
#if (FTDI_DEV != FT232H)
static volatile uint32_t pending_uart_baud = 115200;
static volatile uint8_t  pending_uart_databits = 8;
static volatile uint8_t  pending_uart_parity = 0;
static volatile uint8_t  pending_uart_stopbits = 0;
#endif

void ftdi_poll_pending_ctrl(void)
{
	if (!pending_ctrl_mask) {
		return;
	}
	NVIC_DisableIRQ(USBHS_IRQn);
	uint32_t mask = pending_ctrl_mask;
	pending_ctrl_mask = 0;
	uint8_t  jtag_bm = pending_jtag_bitmode;
#if (FTDI_DEV != FT232H)
	uint32_t u_baud = pending_uart_baud;
	uint8_t  u_db   = pending_uart_databits;
	uint8_t  u_par  = pending_uart_parity;
	uint8_t  u_sb   = pending_uart_stopbits;
#endif
	NVIC_EnableIRQ(USBHS_IRQn);

	if (mask & CTRL_PEND_JTAG_RESET_SIO) {
		ftdevs[0].timeout = time_ms + DEFAULT_FTDI_LATENCY_TIMER;
		/* 安全复位：保留在途 IN DMA (jtag_write_busy) 与 Reset 之后到达的新 OUT 包，避免直接 jtag_init() 踩乱 DMA */
		usbhs_irq_mask_fast();
		*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][0] = STATUS_WORD;
		jtag_resp_size = 2;
		mpsse_reset();
		uint32_t cur_gen = jtag_out_purge_gen;
		for (uint8_t i = 0; i < 2U; i++) {
			if (jtag_out_full[i] && jtag_out_pkt_gen[i] != cur_gen) {
				jtag_out_full[i] = 0;
				jtag_out_len[i] = 0;
			}
		}
		if (!jtag_out_full[jtag_out_rd_idx]) {
			if (jtag_out_full[jtag_out_rd_idx ^ 1U]) {
				jtag_out_rd_idx ^= 1U;
			} else {
				jtag_out_rd_idx = jtag_out_rx_idx;
				jtag_req_size = 0;
			}
		}
		if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
			jtag_out_start(0);
		}
		usbhs_irq_unmask_fast();
	}
	if (mask & CTRL_PEND_JTAG_BITMODE) {
		usbhs_irq_mask_fast();
		mpsse_reset();
		if (jtag_bm == 0x02U) {
			jtag_setup();
		} else {
			jtag_exit();
		}
		usbhs_irq_unmask_fast();
	}
	if (!(mask & CTRL_PEND_JTAG_RESET_SIO)) {
		if (mask & CTRL_PEND_JTAG_PURGE_RX) {
			/* 仅清空未提交的填充缓冲，不干扰另一槽位在途 IN DMA (jtag_write_busy) */
			usbhs_irq_mask_fast();
			*(uint16_t *)&jtag_resp_buf[jtag_fill_idx][0] = STATUS_WORD;
			jtag_resp_size = 2;
			usbhs_irq_unmask_fast();
		}
		if (mask & CTRL_PEND_JTAG_PURGE_TX) {
			/* 对齐 FT2232H：仅清空 PURGE_TX 之前的未消费 OUT 缓冲与命令解析状态机，保留时钟/分频/Loopback/GPIO 配置 */
			usbhs_irq_mask_fast();
			mpsse_purge_tx();
			uint32_t cur_gen = jtag_out_purge_gen;
			for (uint8_t i = 0; i < 2U; i++) {
				if (jtag_out_full[i] && jtag_out_pkt_gen[i] != cur_gen) {
					jtag_out_full[i] = 0;
					jtag_out_len[i] = 0;
				}
			}
			if (!jtag_out_full[jtag_out_rd_idx]) {
				if (jtag_out_full[jtag_out_rd_idx ^ 1U]) {
					jtag_out_rd_idx ^= 1U;
				} else {
					jtag_out_rd_idx = jtag_out_rx_idx;
					jtag_req_size = 0;
				}
			}
			if (!jtag_out_armed && !jtag_out_full[jtag_out_rx_idx]) {
				jtag_out_start(0);
			}
			usbhs_irq_unmask_fast();
		}
	}
#if (FTDI_DEV != FT232H)
	if (mask & CTRL_PEND_UART_RESET_SIO) {
		ftdevs[1].timeout = time_ms + DEFAULT_FTDI_LATENCY_TIMER;
		cdc_uart_purge(1, 1);
	} else {
		if (mask & CTRL_PEND_UART_PURGE_RX) {
			cdc_uart_purge(1, 0);
		}
		if (mask & CTRL_PEND_UART_PURGE_TX) {
			cdc_uart_purge(0, 1);
		}
	}
	if (mask & CTRL_PEND_UART_BAUD) {
		cdc_uart_set_baudrate(u_baud);
	}
	if (mask & CTRL_PEND_UART_DATA) {
		cdc_uart_set_data(u_db, u_par, u_sb);
	}
#endif
}

void ftdi_request_bootloader_jump(void)
{
	pending_reset_deadline = time_ms + 30U;
	pending_reset_mode = 2U;
}

void ftdi_poll_pending_reset(void)
{
	if (!pending_reset_mode || time_ms < pending_reset_deadline) {
		return;
	}
	uint8_t mode = pending_reset_mode;
	pending_reset_mode = 0;

	if (mode == 2) {
		RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
		PWR_BackupAccessCmd(ENABLE);
		BKP_WriteBackupRegister(BKP_DR1, SIO_JUMP_BOOTLOADER_MAGIC);
	}
	/* 主动断开 USB 并短延时，确保主机检测到干净热拔插 */
	usbd_deinitialize(0);
	Delay_Ms(15);
	APP_2_IAP();
}

void ftdi_fill_version_info(uint8_t resp[16])
{
	const bl_info_t *bl = (const bl_info_t *)BL_INFO_ADDR;
	uint8_t bl_maj = 0, bl_min = 0, bl_pat = 0;
	if (bl->magic == BL_INFO_MAGIC) {
		bl_maj = bl->ver_major;
		bl_min = bl->ver_minor;
		bl_pat = bl->ver_patch;
	}
	uint8_t hw_flags = 0;
#if (USE_HWSPI == 1)
	hw_flags |= (1U << 0);
#endif
#if defined(FTDI_FORCE_USB_FS) && (FTDI_FORCE_USB_FS == 1)
	hw_flags |= (1U << 1);
#endif
#if defined(BOOTLOADER_BTN_ENABLE) && (BOOTLOADER_BTN_ENABLE == 1)
	hw_flags |= (1U << 2);
#endif
#if defined(TARGET_NRST_ENABLE) && (TARGET_NRST_ENABLE == 1)
	hw_flags |= (1U << 3);
#endif
#if defined(TARGET_VREF_ENABLE) && (TARGET_VREF_ENABLE == 1)
	hw_flags |= (1U << 4);
#endif
#if defined(FTDI_UID_SERIAL) && (FTDI_UID_SERIAL == 1)
	hw_flags |= (1U << 5);
#endif
#if (FTDI_DEV != FT232H)
	hw_flags |= (1U << 6);
#endif
	uint8_t extra_intf = 0;
#if defined(FTDI_EXTRA_INTF_HID) && (FTDI_DEV != FT232H)
	extra_intf = 1;
#elif defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
	extra_intf = 2;
#endif
	uint32_t uid_h = ftdi_uid_hash32();
	resp[0]  = 0xACU;
	resp[1]  = 0xF0U;
	resp[2]  = (uint8_t)APP_VER_MAJOR;
	resp[3]  = (uint8_t)APP_VER_MINOR;
	resp[4]  = (uint8_t)APP_VER_PATCH;
	resp[5]  = bl_maj;
	resp[6]  = bl_min;
	resp[7]  = bl_pat;
	resp[8]  = hw_flags;
	resp[9]  = extra_intf;
	resp[10] = (uint8_t)(uid_h >> 24);
	resp[11] = (uint8_t)(uid_h >> 16);
	resp[12] = (uint8_t)(uid_h >> 8);
	resp[13] = (uint8_t)(uid_h);
	resp[14] = (uint8_t)(g_usb_mps == USB_HS_PACKET_SIZE ? 1U : 0U);
	resp[15] = 0x55U;
}

static 	uint16_t eeprom_buf,data_buf;
volatile uint32_t g_jtag_spi_tmo_cnt = 0U;
#if defined(FTDI_ENABLE_EEPROM_EXT_CMD) && (FTDI_ENABLE_EEPROM_EXT_CMD == 1)
static 	uint8_t  vcmd_resp_buf[16];
static volatile uint8_t pending_diag_clear = 0U;
#endif
int usbd_ftdi_vendor_handler(uint8_t busid,struct usb_setup_packet *setup, uint8_t **data, uint32_t *len)
{
	int port = setup->wIndex&0xff;
	if(port < 1 || port > 2)
		port = 1;
#if defined(FTDI_SWAP_PORT_AB) && (FTDI_SWAP_PORT_AB == 1) && (FTDI_DEV != FT232H)
	/* 物理 Port A(wIndex=1)=UART(逻辑2), 物理 Port B(wIndex=2)=JTAG(逻辑1) */
	port = (port == 1) ? 2 : 1;
#endif
	*len = 0;

	switch (setup->bRequest) {
#if defined(FTDI_ENABLE_LEGACY_EP0_93_95) && (FTDI_ENABLE_LEGACY_EP0_93_95 == 1)
	case SIO_DIAG_REQUEST:
		{
			uint32_t *p = (uint32_t*)dbg_diag_buf;
			p[0]  = dbg_cnt_flush;
			p[1]  = dbg_cnt_flush_to;
			p[2]  = dbg_cnt_flush_ok;
			p[3]  = dbg_cnt_in_start;
			p[4]  = dbg_cnt_in_fail;
			p[5]  = dbg_cnt_out;
			p[6]  = dbg_cnt_handle;
			p[7]  = dbg_cnt_resp_full;
			p[8]  = dbg_cnt_timer_fire;
			p[9]  = jtag_resp_size;
			p[10] = m_state;
			p[11] = ftdevs[0].timeout;
			p[12] = jtag_req_size;
			p[13] = jtag_write_busy;
			p[14] = dbg_cnt_isr_in;
			p[15] = dbg_cnt_isr_out;
			p[16] = dbg_ep1_tx_ctrl;
			p[17] = dbg_ep1_tx_len;
			p[18] = dbg_ep1_tx_dma;
			p[19] = dbg_ep1_max_len;
			p[20] = dbg_endp_config;
			*data = dbg_diag_buf;
			*len = 84;
		}
		break;
#endif
	case SIO_READ_EEPROM_REQUEST:
		if(setup->wIndex<EEPROM_WORD_LEN){ //直接按照最大值（128）来做也可以兼容的，因为这里索引是主机传输的
			eeprom_buf = ftdi_eeprom_info[setup->wIndex];
#if defined(FTDI_ENABLE_EEPROM_EXT_CMD) && (FTDI_ENABLE_EEPROM_EXT_CMD == 1)
		}else if(setup->wIndex >= XLINK_EE_INFO_BASE_WORD &&
		         setup->wIndex < (XLINK_EE_INFO_BASE_WORD + XLINK_EE_INFO_WORD_COUNT)){
			uint32_t off = (uint32_t)(setup->wIndex - XLINK_EE_INFO_BASE_WORD) * 2U;
			ftdi_fill_version_info(vcmd_resp_buf);
			eeprom_buf = (uint16_t)vcmd_resp_buf[off] |
			             ((uint16_t)vcmd_resp_buf[off + 1U] << 8);
		}else if(setup->wIndex == XLINK_EE_DIAG_WDG_CNT_WORD){
			eeprom_buf = BKP_ReadBackupRegister(BKP_DR3);
		}else if(setup->wIndex == XLINK_EE_DIAG_WDG_FRAME_WORD){
			eeprom_buf = BKP_ReadBackupRegister(BKP_DR4);
		}else if(setup->wIndex == XLINK_EE_DIAG_WDG_STAT_WORD){
			eeprom_buf = BKP_ReadBackupRegister(BKP_DR5);
		}else if(setup->wIndex == XLINK_EE_DIAG_WDG_BUDGET_WORD){
			eeprom_buf = BKP_ReadBackupRegister(BKP_DR6);
		}else if(setup->wIndex == XLINK_EE_DIAG_SPI_TMO_WORD){
			eeprom_buf = (g_jtag_spi_tmo_cnt > 0xFFFFU) ? 0xFFFFU : (uint16_t)g_jtag_spi_tmo_cnt;
#endif
		}else{
			eeprom_buf = 0;
		}
		*data = (uint8_t*)&eeprom_buf;
		*len = 2;
		break;
	case SIO_WRITE_EEPROM_REQUEST:
#if defined(FTDI_ENABLE_EEPROM_EXT_CMD) && (FTDI_ENABLE_EEPROM_EXT_CMD == 1)
		if (setup->wIndex == XLINK_EE_JUMP_BL_WORD &&
			setup->wValue == XLINK_EE_JUMP_BL_VAL) {
			ftdi_request_bootloader_jump();
		} else if (setup->wIndex == XLINK_EE_SYS_RESET_WORD &&
			setup->wValue == XLINK_EE_SYS_RESET_VAL) {
			pending_reset_deadline = time_ms + 25;
			pending_reset_mode = 1;
		} else if (setup->wIndex == XLINK_EE_DIAG_CLEAR_WORD &&
			setup->wValue == XLINK_EE_DIAG_CLEAR_VAL) {
			pending_diag_clear = 1U;
		}
#endif
		break;
	case SIO_ERASE_EEPROM_REQUEST:
		break;
#if defined(FTDI_ENABLE_LEGACY_EP0_93_95) && (FTDI_ENABLE_LEGACY_EP0_93_95 == 1)
	case SIO_JUMP_BOOTLOADER_REQUEST:
		USB_LOG_INFO("SIO_JUMP_BOOTLOADER_REQUEST: value %04x, index %04x\n", setup->wValue, setup->wIndex);
		if (setup->wValue == SIO_JUMP_BOOTLOADER_MAGIC &&
			setup->wIndex == SIO_JUMP_BOOTLOADER_MAGIC) {
			/* 延迟到主循环执行，确保 EP0 Status 阶段先正常 ACK 给主机，且不擦写 Flash */
			pending_reset_deadline = time_ms + 25;
			pending_reset_mode = 2;
		}
		break;
	case SIO_SYSTEM_RESET_REQUEST:
		USB_LOG_INFO("SIO_SYSTEM_RESET_REQUEST: value %04x, index %04x\n", setup->wValue, setup->wIndex);
		if (setup->wValue == SIO_JUMP_BOOTLOADER_MAGIC &&
			setup->wIndex == SIO_JUMP_BOOTLOADER_MAGIC) {
			pending_reset_deadline = time_ms + 25;
			pending_reset_mode = 1;
		}
		break;
#endif
	case SIO_RESET_REQUEST:
		USB_LOG_INFO("SIO_RESET_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);

		if (setup->wValue == 0) { // Reset SIO（延迟到主循环执行，避免打断在途 DMA/状态机）
			if (port == 1) {
				jtag_out_purge_gen++;
				pending_ctrl_mask |= CTRL_PEND_JTAG_RESET_SIO;
			}
#if (FTDI_DEV != FT232H)
			else if (port == 2) {
				pending_ctrl_mask |= CTRL_PEND_UART_RESET_SIO;
			}
#endif
		} else if (setup->wValue == 1) { // Purge RX buffer
			if (port == 1) {
				pending_ctrl_mask |= CTRL_PEND_JTAG_PURGE_RX;
			}
#if (FTDI_DEV != FT232H)
			else if (port == 2) {
				pending_ctrl_mask |= CTRL_PEND_UART_PURGE_RX;
			}
#endif
		} else if (setup->wValue == 2) { // Purge TX buffer
			if (port == 1) {
				jtag_out_purge_gen++;
				pending_ctrl_mask |= CTRL_PEND_JTAG_PURGE_TX;
			}
#if (FTDI_DEV != FT232H)
			else if (port == 2) {
				pending_ctrl_mask |= CTRL_PEND_UART_PURGE_TX;
			}
#endif
		}
		break;
	case SIO_SET_MODEM_CTRL_REQUEST:
		USB_LOG_INFO("SIO_SET_MODEM_CTRL_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		break;
	case SIO_SET_FLOW_CTRL_REQUEST:
		USB_LOG_INFO("SIO_SET_FLOW_CTRL_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		break;
	case SIO_SET_BAUDRATE_REQUEST:
		USB_LOG_INFO("SIO_SET_BAUDRATE_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
#if (FTDI_DEV != FT232H)
		if (port == 2) {
			static const uint8_t frac8[8] = {0, 4, 2, 1, 3, 5, 6, 7};
			uint32_t divisor   = (uint32_t)(setup->wValue & 0x3FFFU);
			uint32_t frac_code = (uint32_t)(((setup->wValue >> 14) & 3U) | (((setup->wIndex >> 8) & 1U) << 2));
			uint32_t hispd     = (setup->wIndex & 0x0200U) ? 1U : 0U;
			uint32_t base_clk  = hispd ? 12000000U : 3000000U;
			uint32_t baud;
			if (divisor == 0U) {
				baud = base_clk;
			} else if (divisor == 1U && frac_code == 0U) {
				baud = hispd ? 8000000U : 2000000U;
			} else {
				uint32_t denom = divisor * 8U + frac8[frac_code];
				baud = (denom > 0U) ? ((base_clk * 8U + denom / 2U) / denom) : 115200U;
			}
			pending_uart_baud = baud;
			pending_ctrl_mask |= CTRL_PEND_UART_BAUD;
		}
#endif
		break;
	case SIO_SET_DATA_REQUEST:
		USB_LOG_INFO("SIO_SET_DATA_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
#if (FTDI_DEV != FT232H)
		if (port == 2) {
			/**
			 * D0-D7 databits  BITS_7=7, BITS_8=8
			 * D8-D10 parity   NONE=0, ODD=1, EVEN=2, MARK=3, SPACE=4
			 * D11-D12         STOP_BIT_1=0, STOP_BIT_15=1, STOP_BIT_2=2
			 **/
			pending_uart_databits = (uint8_t)(setup->wValue & 0xFFU);
			pending_uart_parity   = (uint8_t)((setup->wValue >> 8) & 0x07U);
			pending_uart_stopbits = (uint8_t)((setup->wValue >> 11) & 0x03U);
			pending_ctrl_mask |= CTRL_PEND_UART_DATA;
		}
#endif
		break;
	case SIO_POLL_MODEM_STATUS_REQUEST:
		USB_LOG_INFO("SIO_POLL_MODEM_STATUS_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		data_buf = STATUS_WORD;  //TODO:这个请求是否要处理,目前就用固定值得了
		*data = (uint8_t*)&data_buf;
		*len = 2;
		break;
	case SIO_SET_EVENT_CHAR_REQUEST:
		USB_LOG_INFO("SIO_SET_EVENT_CHAR_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		break;
	case SIO_SET_ERROR_CHAR_REQUEST:
			USB_LOG_INFO("SIO_SET_ERROR_CHAR_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		break;
	case SIO_SET_LATENCY_TIMER_REQUEST:
		{
			USB_LOG_INFO("SIO_SET_LATENCY_TIMER_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
				setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
			uint8_t lat = (uint8_t)(setup->wValue & 0xFFU);
			if (lat < 1U) {
				lat = 1U;
			}
			ftdevs[port-1].latency_timer = lat;
		}
		break;
	case SIO_GET_LATENCY_TIMER_REQUEST:
			USB_LOG_INFO("SIO_GET_LATENCY_TIMER_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		*data = (uint8_t*)&ftdevs[port-1].latency_timer;
		*len = 1;
		break;
	case SIO_SET_BITMODE_REQUEST:
		USB_LOG_INFO("SIO_SET_BITMODE_REQUEST: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		{
			uint8_t mode = (uint8_t)(setup->wValue >> 8);
			ftdevs[port-1].bitmode = mode;
			if (port == 1) {
				pending_jtag_bitmode = mode;
				pending_ctrl_mask |= CTRL_PEND_JTAG_BITMODE;
			}
		}
		break;
	default:
		USB_LOG_INFO("FTDI: type %02x request %02x, value %04x, index %04x, length %04x\n",
			setup->bmRequestType, setup->bRequest, setup->wValue, setup->wIndex, setup->wLength);
		return -1;
	}

	return 0;
}

#if defined(FTDI_EXTRA_INTF_HID) && (FTDI_DEV != FT232H)
static const uint8_t hid_custom_report_desc[HID_REPORT_DESC_SIZE] = {
	0x06, 0x00, 0xFF, /* Usage Page (Vendor Defined 0xFF00) */
	0x09, 0x01,       /* Usage (0x01) */
	0xA1, 0x01,       /* Collection (Application) */
	0x15, 0x00,       /*   Logical Minimum (0) */
	0x26, 0xFF, 0x00, /*   Logical Maximum (255) */
	0x75, 0x08,       /*   Report Size (8) */
	0x95, HID_EP_MPS, /*   Report Count (64) */
	0x09, 0x01,       /*   Usage (0x01) */
	0x81, 0x02,       /*   Input (Data,Var,Abs) */
	0x95, HID_EP_MPS, /*   Report Count (64) */
	0x09, 0x01,       /*   Usage (0x01) */
	0x91, 0x02,       /*   Output (Data,Var,Abs) */
	0xC0              /* End Collection */
};

static struct usbd_interface extra_intf;
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t extra_rx_buf[HID_EP_MPS];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t extra_tx_buf[HID_EP_MPS];

static void extra_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep;
	if (nbytes > 0) {
		uint32_t copy_len = (nbytes > HID_EP_MPS) ? HID_EP_MPS : nbytes;
		memset(extra_tx_buf, 0, HID_EP_MPS);
		memcpy(extra_tx_buf, extra_rx_buf, copy_len);
		extra_tx_buf[0] ^= 0x80U; /* Echo marker for host verification */
		usbd_ep_start_write(busid, EXTRA_IN_EP, extra_tx_buf, HID_EP_MPS);
	}
	usbd_ep_start_read(busid, EXTRA_OUT_EP, extra_rx_buf, HID_EP_MPS);
}

static void extra_in_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)busid; (void)ep; (void)nbytes;
}

static struct usbd_endpoint extra_out_ep = {
	.ep_addr = EXTRA_OUT_EP,
	.ep_cb   = extra_out_callback
};

static struct usbd_endpoint extra_in_ep = {
	.ep_addr = EXTRA_IN_EP,
	.ep_cb   = extra_in_callback
};
#elif defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
#include "dap_transport.h"
static struct usbd_interface extra_intf;
static volatile uint8_t extra_usb_busid = 0;

static void extra_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep;
	extra_usb_busid = busid;
	dap_transport_on_rx_isr(busid, EXTRA_OUT_EP, nbytes);
}

static void extra_in_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
	(void)ep; (void)nbytes;
	dap_transport_on_tx_done_isr(busid, EXTRA_IN_EP);
}

static struct usbd_endpoint extra_out_ep = {
	.ep_addr = EXTRA_OUT_EP,
	.ep_cb   = extra_out_callback
};

static struct usbd_endpoint extra_in_ep = {
	.ep_addr = EXTRA_IN_EP,
	.ep_cb   = extra_in_callback
};
#endif

void ftdi_poll_extra_intf(void)
{
#if defined(FTDI_EXTRA_INTF_WINUSB) && (FTDI_DEV != FT232H)
	dap_transport_poll(extra_usb_busid, EXTRA_IN_EP, EXTRA_OUT_EP);
#endif
}

/* USBHS SOF 链路状态跟踪与看门狗取证快照（仅在 main() 顶层轮询，不进嵌套 soft_timer_task） */
static volatile uint8_t  g_usb_configured  = 0U;
static volatile uint8_t  g_usb_suspended   = 0U;
static volatile uint32_t g_usb_event_ts_ms = 0U;
static volatile uint32_t g_usb_session_gen = 0U;

volatile uint32_t g_usbhs_wdg_recoveries   = 0U;
volatile uint16_t g_usbhs_wdg_last_frame   = 0U;
volatile uint8_t  g_usbhs_wdg_last_mis_st  = 0U;
volatile uint8_t  g_usbhs_wdg_last_suspend = 0U;

#ifndef USBHS_SOF_WDG_ENABLE
#define USBHS_SOF_WDG_ENABLE 1
#endif
#define XLINK_USBHS_MIS_SUSPEND    0x04U
#define XLINK_USBHS_MIS_BUS_RESET  0x08U
#define XLINK_USBHS_WDG_MAX_BUDGET 2U

void ftdi_usbhs_sof_wdg_poll(void)
{
#if defined(FTDI_ENABLE_EEPROM_EXT_CMD) && (FTDI_ENABLE_EEPROM_EXT_CMD == 1)
	if (pending_diag_clear) {
		pending_diag_clear = 0U;
		RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
		PWR_BackupAccessCmd(ENABLE);
		BKP_WriteBackupRegister(BKP_DR3, 0U);
		BKP_WriteBackupRegister(BKP_DR4, 0U);
		BKP_WriteBackupRegister(BKP_DR5, 0U);
		BKP_WriteBackupRegister(BKP_DR6, 0U);
		g_jtag_spi_tmo_cnt = 0U;
	}
#endif
#if defined(USBHS_SOF_WDG_ENABLE) && (USBHS_SOF_WDG_ENABLE == 1)
	static uint32_t s_sample_ts       = 0U;
	static uint32_t s_last_gen        = 0U;
	static uint32_t s_healthy_start   = 0U;
	static uint16_t s_last_frame      = 0U;
	static uint16_t s_freeze_cnt      = 0U;
	static uint8_t  s_seen_active     = 0U;
	static uint8_t  s_budget_cleared  = 0U;

	/* RV32 上单次读取 32 位毫秒时间戳天然原子，无符号差值免疫回绕 */
	uint32_t now = (uint32_t)time_ms;
	if ((uint32_t)(now - s_sample_ts) < 50U) {
		return;
	}
	s_sample_ts = now;

	uint32_t gen = g_usb_session_gen;
	if (gen != s_last_gen) {
		s_last_gen      = gen;
		s_freeze_cnt    = 0U;
		s_seen_active   = 0U;
		s_healthy_start = now;
		s_last_frame    = USBHSD->FRAME_NO;
		return;
	}

	uint8_t dev_ad = USBHSD->DEV_AD & 0x7FU;
	uint8_t mis_st = USBHSD->MIS_ST;
	bool    is_cfg = (g_usb_configured != 0U) && usb_device_is_configured(0);
	bool    is_sus = (g_usb_suspended  != 0U) || usb_device_is_suspend(0);

	/* 未枚举、已挂起、总线复位、IAP/复位中、或事件宽限期（250 ms）内一律解除武装 */
	if (!is_cfg || is_sus || pending_reset_mode != 0U ||
	    dev_ad == 0U ||
	    (mis_st & (XLINK_USBHS_MIS_SUSPEND | XLINK_USBHS_MIS_BUS_RESET)) != 0U ||
	    (uint32_t)(now - g_usb_event_ts_ms) < 250U) {
		s_freeze_cnt    = 0U;
		s_healthy_start = now;
		if (!is_cfg || dev_ad == 0U) {
			s_seen_active = 0U;
		}
		s_last_frame = USBHSD->FRAME_NO;
		return;
	}

	uint16_t frame_no = USBHSD->FRAME_NO;
	if (!s_seen_active) {
		if (frame_no != s_last_frame) {
			s_seen_active   = 1U;
			s_last_frame    = frame_no;
			s_healthy_start = now;
		}
		s_freeze_cnt = 0U;
		return;
	}

	if (frame_no != s_last_frame) {
		s_last_frame = frame_no;
		s_freeze_cnt = 0U;
		/* 连续健康收到有效帧满 60 s 后自动清零跨复位连续恢复预算 BKP_DR6（保留累计 DR3） */
		if (!s_budget_cleared && (uint32_t)(now - s_healthy_start) >= 60000U) {
			s_budget_cleared = 1U;
			if (BKP_ReadBackupRegister(BKP_DR6) != 0U) {
				RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
				PWR_BackupAccessCmd(ENABLE);
				BKP_WriteBackupRegister(BKP_DR6, 0U);
			}
		}
		return;
	}

	/* 采样间隔 >= 50 ms，连续 60 次（正常调度下名义约 3.0 s）FRAME_NO 无变化触发 */
	if (++s_freeze_cnt < 60U) {
		return;
	}

	/* 触发前完整二次复核：重读会话代次、配置态、地址、帧号与总线状态，防 ISR 竞态 */
	mis_st = USBHSD->MIS_ST;
	dev_ad = USBHSD->DEV_AD & 0x7FU;
	uint16_t frame_recheck = USBHSD->FRAME_NO;
	if (g_usb_session_gen != gen ||
	    !g_usb_configured || !usb_device_is_configured(0) ||
	    g_usb_suspended || usb_device_is_suspend(0) ||
	    pending_reset_mode != 0U || dev_ad == 0U ||
	    frame_recheck != frame_no ||
	    (mis_st & (XLINK_USBHS_MIS_SUSPEND | XLINK_USBHS_MIS_BUS_RESET)) != 0U ||
	    (uint32_t)(now - g_usb_event_ts_ms) < 250U) {
		s_freeze_cnt = 0U;
		return;
	}

	/* 跨复位连续自动恢复预算（BKP_DR6）：最多连续自动恢复 2 次，防止持续异常引起重连风暴 */
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
	PWR_BackupAccessCmd(ENABLE);
	uint16_t bkp_budget = BKP_ReadBackupRegister(BKP_DR6);
	if (bkp_budget >= XLINK_USBHS_WDG_MAX_BUDGET) {
		s_freeze_cnt = 0U;
		return;
	}

	/* 先写冻结快照 DR4/DR5，再饱和递增累计次数 DR3，最后递增连续预算 DR6 */
	uint8_t sus_reg = USBHSD->SUSPEND;
	g_usbhs_wdg_recoveries++;
	g_usbhs_wdg_last_frame   = frame_no;
	g_usbhs_wdg_last_mis_st  = mis_st;
	g_usbhs_wdg_last_suspend = sus_reg;

	BKP_WriteBackupRegister(BKP_DR4, frame_no);
	BKP_WriteBackupRegister(BKP_DR5, (uint16_t)(((uint16_t)sus_reg << 8) | mis_st));
	uint16_t bkp_cnt = BKP_ReadBackupRegister(BKP_DR3);
	if (bkp_cnt < 0xFFFFU) {
		bkp_cnt++;
	}
	BKP_WriteBackupRegister(BKP_DR3, bkp_cnt);
	BKP_WriteBackupRegister(BKP_DR6, (uint16_t)(bkp_budget + 1U));

	/* 实测路径中系统复位方案稳定恢复 USBHS 通信：断开 D+ 并等待名义 60 ms 后执行 NVIC_SystemReset */
	led_set_configured(0);
	usb_dc_deinit(0);
	IWDG_ReloadCounter();
	Delay_Ms(60);
	IWDG_ReloadCounter();
	NVIC_SystemReset();
#endif
}

static void usbd_event_handler(uint8_t busid, uint8_t event)
{
	switch (event) {
		case USBD_EVENT_ERROR: /** USB error reported by the controller */
			break; 
		case USBD_EVENT_RESET: /** USB reset */
			g_usb_configured  = 0U;
			g_usb_suspended   = 0U;
			g_usb_event_ts_ms = (uint32_t)time_ms;
			g_usb_session_gen++;
			pending_ctrl_mask = 0;
			led_set_configured(0);
			g_usb_mps = USB_PACKET_SIZE;
			jtag_init();
			mpsse_reset();
			ftdevs[0].timeout = 0;
			ftdevs[0].latency_timer = DEFAULT_FTDI_LATENCY_TIMER;
			#if FTDI_DEV==FT232H
			#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
			ftdevs[1].timeout = 0;
			ftdevs[1].latency_timer = DEFAULT_FTDI_LATENCY_TIMER;
			cdc_uart_reset(busid);
			#if defined(FTDI_EXTRA_INTF_WINUSB)
			dap_transport_reset();
			#endif
			#endif
			USB_LOG_INFO("USBD Event: RESET\n");
			break;
		case USBD_EVENT_SOF: /** Start of Frame received */
			USB_LOG_INFO("USBD Event: SOF\n");
			break;
		case USBD_EVENT_CONNECTED:
			USB_LOG_INFO("USBD Event: CONNECTED\n");
			break;
		case USBD_EVENT_DISCONNECTED:
			g_usb_configured  = 0U;
			g_usb_suspended   = 0U;
			g_usb_event_ts_ms = (uint32_t)time_ms;
			g_usb_session_gen++;
			led_set_configured(0);
			USB_LOG_INFO("USBD Event: DISCONNECTED\n");
			break;
		case USBD_EVENT_SUSPEND: /** USB connection suspended by the HOST */
			g_usb_suspended   = 1U;
			g_usb_event_ts_ms = (uint32_t)time_ms;
			g_usb_session_gen++;
			led_set_configured(0);
			USB_LOG_INFO("USBD Event: SUSPEND\n");
			break;
		case USBD_EVENT_RESUME: /** USB connection resumed by the HOST */
			g_usb_suspended   = 0U;
			g_usb_event_ts_ms = (uint32_t)time_ms;
			g_usb_session_gen++;
			led_set_configured(1);
			USB_LOG_INFO("USBD Event: RESUME\n");
			break;
		case USBD_EVENT_CONFIGURED: /** USB configuration done */
			g_usb_configured  = 1U;
			g_usb_suspended   = 0U;
			g_usb_event_ts_ms = (uint32_t)time_ms;
			g_usb_session_gen++;
			led_set_configured(1);
			g_usb_mps = (usbd_get_port_speed(busid) == USB_SPEED_HIGH)
			            ? USB_HS_PACKET_SIZE : USB_FS_PACKET_SIZE;
			jtag_init();
			mpsse_reset();
			/* setup first out ep read transfer */
			jtag_out_start(busid);
			jtag_in_submit(busid, 0);
			#if FTDI_DEV==FT232H
			#elif FTDI_DEV==FT2232H||FTDI_DEV==FT4232H
			cdc_uart_configured(busid);
			#if defined(FTDI_EXTRA_INTF_HID)
			usbd_ep_start_read(busid, EXTRA_OUT_EP, extra_rx_buf, HID_EP_MPS);
			#elif defined(FTDI_EXTRA_INTF_WINUSB)
			extra_usb_busid = busid;
			dap_transport_init(g_usb_mps, g_usb_serial_str);
			dap_transport_start_rx(busid, EXTRA_OUT_EP);
			#endif
			#endif
			USB_LOG_INFO("USBD Event: CONFIGURED\n");
			break;
		case USBD_EVENT_SET_REMOTE_WAKEUP:
			USB_LOG_INFO("USBD Event: SET_REMOTE_WAKEUP\n");
			break;
		case USBD_EVENT_CLR_REMOTE_WAKEUP:
			USB_LOG_INFO("USBD Event: CLR_REMOTE_WAKEUP\n");
			break;
		case USBD_EVENT_INIT: /** USB init done when call usbd_initialize */
			USB_LOG_INFO("USBD Event: USB init done\n");
			break;
		case USBD_EVENT_DEINIT: /** USB deinit done when call usbd_deinitialize */
			USB_LOG_INFO("USBD Event: USB deinit done\n");
			break;
		default:
			USB_LOG_INFO("USBD Unknown Event: %d\n",event);
			break;
	}
}

void ftdi_notify_handler(uint8_t busid, uint8_t event, void *arg)
{
	switch (event)
	{
		case USBD_EVENT_INIT:
			break;
		case USBD_EVENT_RESET:
			break;
		case USBD_EVENT_CONFIGURED :
			break;
		case USBD_EVENT_SET_INTERFACE: 
			USB_LOG_INFO("ftdi notify USBD_EVENT_SET_INTERFACE:%d\n",(*(uint8_t*)(arg)));
			break;
		case USBD_EVENT_CLR_HALT:
			{
				uint8_t ep = (uint8_t)(uintptr_t)arg;
				if (ep == JTAG_IN_EP) {
					/* usbd_ep_clear_stall() 已将 TX 端点硬件置回 NAK|DATA0，同步释放 jtag_write_busy 防止卡死 */
					jtag_write_busy = 0;
					if (jtag_resp_size > 2) {
						ftdevs[0].timeout = time_ms + 1U;
					}
				} else if (ep == JTAG_OUT_EP) {
					/* usbd_ep_clear_stall() 已将 RX 端点恢复为 ACK|DATA0；若两槽均满则腾出非消费槽位并重新挂读 */
					if (!jtag_out_armed && jtag_out_full[jtag_out_rx_idx]) {
						uint8_t safe_idx = (uint8_t)(jtag_out_rd_idx ^ 1U);
						jtag_out_rx_idx = safe_idx;
						jtag_out_full[safe_idx] = 0;
						jtag_out_len[safe_idx] = 0;
					}
					jtag_out_armed = 0;
					jtag_out_start(busid);
				}
			}
			break;
		case USBD_EVENT_DEINIT: 
			break;
		default:
			USB_LOG_INFO("ftdi notify event:%d\n",event);
			break;
	}	
}
struct usbd_interface *usbd_ftdi_init_intf(uint8_t busid, struct usbd_interface *intf)
{
    (void)busid;

    intf->class_interface_handler = NULL;
    intf->class_endpoint_handler = NULL;
    intf->vendor_handler = usbd_ftdi_vendor_handler;
    intf->notify_handler = ftdi_notify_handler;

    return intf;
}


void usb_dc_user_init(uint8_t busid, uintptr_t reg_base)
{
	/* 预先使能 PWR/BKP 时钟，确保 EP0 扩展诊断读取 BKP_DR3..DR6 时无需在 ISR 中改写 RCC */
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
	jtag_init();

#ifdef CONFIG_USBDEV_ADVANCE_DESC
    usbd_desc_register(busid, &FTlink_descriptor);
#else
    usbd_desc_register(busid, cdc_descriptor);
#endif

#if defined(FTDI_SWAP_PORT_AB) && (FTDI_SWAP_PORT_AB == 1) && (FTDI_DEV != FT232H)
	/* Port A (Intf 0): UART, Port B (Intf 1): JTAG/MPSSE */
	cdc_uart_init(busid, UART_INTF, UART_OUT_EP, UART_IN_EP);
	usbd_add_interface(busid, usbd_ftdi_init_intf(busid, &jtag_intf));
	usbd_add_endpoint(busid, &jtag_out_ep);
	usbd_add_endpoint(busid, &jtag_in_ep);
#else
	/* Port A (Intf 0): JTAG/MPSSE */
	usbd_add_interface(busid, usbd_ftdi_init_intf(busid, &jtag_intf));
	usbd_add_endpoint(busid, &jtag_out_ep);
	usbd_add_endpoint(busid, &jtag_in_ep);

#if (FTDI_DEV != FT232H)
	/* Port B (Intf 1): UART */
	cdc_uart_init(busid, UART_INTF, UART_OUT_EP, UART_IN_EP);
#endif
#endif

#if (FTDI_DEV != FT232H)

#if defined(FTDI_EXTRA_INTF_HID)
	/* Interface 2: Custom HID (CMSIS-DAP v1 ready) */
	usbd_add_interface(busid, usbd_hid_init_intf(busid, &extra_intf, hid_custom_report_desc, sizeof(hid_custom_report_desc)));
	usbd_add_endpoint(busid, &extra_out_ep);
	usbd_add_endpoint(busid, &extra_in_ep);
#elif defined(FTDI_EXTRA_INTF_WINUSB)
	/* Interface 2: Bulk WinUSB (MS OS 2.0, CMSIS-DAP v2 ready) */
	memset(&extra_intf, 0, sizeof(extra_intf));
	usbd_add_interface(busid, &extra_intf);
	usbd_add_endpoint(busid, &extra_out_ep);
	usbd_add_endpoint(busid, &extra_in_ep);
#endif
#endif
	usbd_initialize(busid, reg_base, usbd_event_handler);
}
