

#include "main.h"
#include "board_cfg.h"
#include "led_status.h"
#include "usbd_core.h"
#include "ftdi.h"
#include "usbd_ftdi.h"
#include "ftdi_mpsse.h"

#define MPSSE_DEBUG_ENABLE 0

#if (MPSSE_DEBUG_ENABLE==1)
    #define MPSSE_DEBUG(fmt, ...) printf("[MPSSE] " fmt, ##__VA_ARGS__)
#else
    #define MPSSE_DEBUG(fmt, ...) // 空定义，完全移除调试代码
#endif
/******************************************************************************/


static inline void set_tdi(int val)
{
	if(val){
		TDI_PORT->BSHR = TDI_MASK;
	}else{
		TDI_PORT->BCR  = TDI_MASK;
	}
}


static inline void set_tck(int val)
{
	if(val){
		TCK_PORT->BSHR = TCK_MASK;
	}else{
		TCK_PORT->BCR  = TCK_MASK;
	}
}
//C语言版模拟IO操作TODO:先放这里

//ftdi mpsse中，传输数据一定是字节，对于bit传输，长度不会超过8，这里暂时不修改
#define USE_C_JTAG 1
#if (USE_C_JTAG==1)
/* 提前声明控制标志，供内部回环 (0x84/0x85) 使用 */
static int m_ctrl = CTRL_DIV5;

u8 jtag_trans_lsb_0_c(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_lsb_1_c(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_msb_0_c(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_msb_1_c(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_tms_0_c(u8 data, u16 bcnt, u16 delay);
u8 jtag_trans_tms_1_c(u8 data, u16 bcnt, u16 delay);

static inline void jtag_half_delay(u16 delay)
{
    if (delay > 1) {
        for (volatile u32 d = 1; d < delay; d++) {
            asm volatile ("nop");
        }
    }
}

// LSB first, TCK starts at 0, write on falling (-ve), sample on rising (+ve)
u8 jtag_trans_lsb_0_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BCR = TCK_MASK;

        if(data & 0x01) {
            TDI_PORT->BSHR = TDI_MASK;
        } else {
            TDI_PORT->BCR = TDI_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (data & 0x01);
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BSHR = TCK_MASK;

        rdata >>= 1;
        if(tdo_bit) {
            rdata |= 0x80;
        }

        data >>= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BCR = TCK_MASK;
    return rdata;
}

// LSB first, TCK starts at 1, write on rising (+ve), sample on falling (-ve)
u8 jtag_trans_lsb_1_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BSHR = TCK_MASK;

        if(data & 0x01) {
            TDI_PORT->BSHR = TDI_MASK;
        } else {
            TDI_PORT->BCR = TDI_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (data & 0x01);
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BCR = TCK_MASK;

        rdata >>= 1;
        if(tdo_bit) {
            rdata |= 0x80;
        }

        data >>= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BSHR = TCK_MASK;
    return rdata;
}

// MSB first, TCK starts at 0, write on falling (-ve), sample on rising (+ve)
u8 jtag_trans_msb_0_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BCR = TCK_MASK;

        if(data & 0x80) {
            TDI_PORT->BSHR = TDI_MASK;
        } else {
            TDI_PORT->BCR = TDI_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (data & 0x80) ? 1 : 0;
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BSHR = TCK_MASK;

        rdata <<= 1;
        if(tdo_bit) {
            rdata |= 0x01;
        }

        data <<= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BCR = TCK_MASK;
    return rdata;
}

// MSB first, TCK starts at 1, write on rising (+ve), sample on falling (-ve)
u8 jtag_trans_msb_1_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BSHR = TCK_MASK;

        if(data & 0x80) {
            TDI_PORT->BSHR = TDI_MASK;
        } else {
            TDI_PORT->BCR = TDI_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (data & 0x80) ? 1 : 0;
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BCR = TCK_MASK;

        rdata <<= 1;
        if(tdo_bit) {
            rdata |= 0x01;
        }

        data <<= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BSHR = TCK_MASK;
    return rdata;
}

// TMS mode, TCK starts at 0, write on falling (-ve), sample on rising (+ve)
u8 jtag_trans_tms_0_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BCR = TCK_MASK;

        if(data & 0x01) {
            TMS_PORT->BSHR = TMS_MASK;
        } else {
            TMS_PORT->BCR = TMS_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (TDI_PORT->OUTDR & TDI_MASK) ? 1 : 0;
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BSHR = TCK_MASK;

        rdata >>= 1;
        if(tdo_bit) {
            rdata |= 0x80;
        }

        data >>= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BCR = TCK_MASK;
    return rdata;
}

// TMS mode, TCK starts at 1, write on rising (+ve), sample on falling (-ve)
u8 jtag_trans_tms_1_c(u8 data, u16 bcnt, u16 delay)
{
    u8 rdata = 0;
    u32 tdo_bit;

    while(bcnt--) {
        TCK_PORT->BSHR = TCK_MASK;

        if(data & 0x01) {
            TMS_PORT->BSHR = TMS_MASK;
        } else {
            TMS_PORT->BCR = TMS_MASK;
        }

        jtag_half_delay(delay);

        if (m_ctrl & CTRL_LOOPBACK) {
            tdo_bit = (TDI_PORT->OUTDR & TDI_MASK) ? 1 : 0;
        } else {
            tdo_bit = (TDO_PORT->INDR & (1 << GPIO_TDO)) ? 1 : 0;
        }

        TCK_PORT->BCR = TCK_MASK;

        rdata >>= 1;
        if(tdo_bit) {
            rdata |= 0x80;
        }

        data >>= 1;

        jtag_half_delay(delay);
    }

    TCK_PORT->BSHR = TCK_MASK;
    return rdata;
}
#else
static int m_ctrl = CTRL_DIV5;
#endif


/* ADBUS / ACBUS 影子寄存器与未映射输入位兼容上拉掩码（满足 Vivado/Digilent 线缆在位检测，同时不破坏 0x80/0x82 真实输出回读） */
#define FTDI_ADBUS_COMPAT_MASK  0xD0
#define FTDI_ACBUS_COMPAT_MASK  0xFF

static uint8_t adbus_val = 0x0B;
static uint8_t adbus_dir = 0x0B;
static uint8_t acbus_val = 0xFF;
static uint8_t acbus_dir = 0x00;

static void apply_acbus_pins(int val, int dir);

static void set_gpio(int id, int val, int dir)
{
	int pd, pv;

	if(id==1) {
		acbus_val = (uint8_t)val;
		acbus_dir = (uint8_t)dir;
		apply_acbus_pins(val, dir);
		return;
	}

	adbus_val = (uint8_t)val;
	adbus_dir = (uint8_t)dir;

	pd = (dir&1)? DIR_OUT : DIR_IN;
	pv = (val&1)? 1: 0;
	gpio_mode(TCK_GROUP, GPIO_TCK, pd, pv); //  TCK

	pd = (dir&2)? DIR_OUT : DIR_IN;
	pv = (val&2)? 1: 0;
	gpio_mode(TDI_GROUP, GPIO_TDI, pd, pv); //  TDI

	pd = (dir&4)? DIR_OUT : DIR_IN;
	pv = (val&4)? 1: 0;
	gpio_mode(TDO_GROUP, GPIO_TDO, pd, pv); //  TDO

	pd = (dir&8)? DIR_OUT : DIR_IN;
	pv = (val&8)? 1: 0;
	gpio_mode(TMS_GROUP, GPIO_TMS, pd, pv); //  TMS

	/* 统一处理 ADBUS4~7 可配置扩展 GPIO (由 board_cfg.h 宏控制) */
#define APPLY_EXT_PIN(en, port, pin, od, in_mode, bit_idx) \
	do { \
		if (en) { \
			GPIO_InitTypeDef gi = {0}; \
			gi.GPIO_Pin   = (pin); \
			gi.GPIO_Speed = GPIO_Speed_10MHz; \
			if (dir & (1U << (bit_idx))) { \
				gi.GPIO_Mode = (od) ? GPIO_Mode_Out_OD : GPIO_Mode_Out_PP; \
				GPIO_Init((port), &gi); \
				GPIO_WriteBit((port), (pin), (val & (1U << (bit_idx))) ? Bit_SET : Bit_RESET); \
			} else { \
				gi.GPIO_Mode = (in_mode); \
				GPIO_Init((port), &gi); \
			} \
		} \
	} while (0)

	APPLY_EXT_PIN(MPSSE_ADBUS4_ENABLE, MPSSE_ADBUS4_PORT, MPSSE_ADBUS4_PIN, MPSSE_ADBUS4_OPEN_DRAIN, MPSSE_ADBUS4_IN_MODE, 4U);
	APPLY_EXT_PIN(MPSSE_ADBUS5_ENABLE, MPSSE_ADBUS5_PORT, MPSSE_ADBUS5_PIN, MPSSE_ADBUS5_OPEN_DRAIN, MPSSE_ADBUS5_IN_MODE, 5U);
	APPLY_EXT_PIN(MPSSE_ADBUS6_ENABLE, MPSSE_ADBUS6_PORT, MPSSE_ADBUS6_PIN, MPSSE_ADBUS6_OPEN_DRAIN, MPSSE_ADBUS6_IN_MODE, 6U);
#if defined(MPSSE_ADBUS7_INPUT_ONLY) && (MPSSE_ADBUS7_INPUT_ONLY == 1)
	/* VREF_DET 模式强制保持只读输入，防止主机 0x80 误设 bit7 输出导致反灌短路 */
	if (MPSSE_ADBUS7_ENABLE) {
		GPIO_InitTypeDef gi = {0};
		gi.GPIO_Pin   = MPSSE_ADBUS7_PIN;
		gi.GPIO_Speed = GPIO_Speed_10MHz;
		gi.GPIO_Mode  = MPSSE_ADBUS7_IN_MODE;
		GPIO_Init(MPSSE_ADBUS7_PORT, &gi);
	}
#else
	APPLY_EXT_PIN(MPSSE_ADBUS7_ENABLE, MPSSE_ADBUS7_PORT, MPSSE_ADBUS7_PIN, MPSSE_ADBUS7_OPEN_DRAIN, MPSSE_ADBUS7_IN_MODE, 7U);
#endif
}

static void release_ext_mpsse_pins(void)
{
	int val = 0xFF, dir = 0x00;
	APPLY_EXT_PIN(MPSSE_ADBUS4_ENABLE, MPSSE_ADBUS4_PORT, MPSSE_ADBUS4_PIN, MPSSE_ADBUS4_OPEN_DRAIN, MPSSE_ADBUS4_IN_MODE, 4U);
	APPLY_EXT_PIN(MPSSE_ADBUS5_ENABLE, MPSSE_ADBUS5_PORT, MPSSE_ADBUS5_PIN, MPSSE_ADBUS5_OPEN_DRAIN, MPSSE_ADBUS5_IN_MODE, 5U);
	APPLY_EXT_PIN(MPSSE_ADBUS6_ENABLE, MPSSE_ADBUS6_PORT, MPSSE_ADBUS6_PIN, MPSSE_ADBUS6_OPEN_DRAIN, MPSSE_ADBUS6_IN_MODE, 6U);
	APPLY_EXT_PIN(MPSSE_ADBUS7_ENABLE, MPSSE_ADBUS7_PORT, MPSSE_ADBUS7_PIN, MPSSE_ADBUS7_OPEN_DRAIN, MPSSE_ADBUS7_IN_MODE, 7U);
	APPLY_EXT_PIN(MPSSE_ACBUS0_ENABLE, MPSSE_ACBUS0_PORT, MPSSE_ACBUS0_PIN, MPSSE_ACBUS0_OPEN_DRAIN, MPSSE_ACBUS0_IN_MODE, 0U);
	APPLY_EXT_PIN(MPSSE_ACBUS1_ENABLE, MPSSE_ACBUS1_PORT, MPSSE_ACBUS1_PIN, MPSSE_ACBUS1_OPEN_DRAIN, MPSSE_ACBUS1_IN_MODE, 1U);
	APPLY_EXT_PIN(MPSSE_ACBUS2_ENABLE, MPSSE_ACBUS2_PORT, MPSSE_ACBUS2_PIN, MPSSE_ACBUS2_OPEN_DRAIN, MPSSE_ACBUS2_IN_MODE, 2U);
	APPLY_EXT_PIN(MPSSE_ACBUS3_ENABLE, MPSSE_ACBUS3_PORT, MPSSE_ACBUS3_PIN, MPSSE_ACBUS3_OPEN_DRAIN, MPSSE_ACBUS3_IN_MODE, 3U);
	APPLY_EXT_PIN(MPSSE_ACBUS4_ENABLE, MPSSE_ACBUS4_PORT, MPSSE_ACBUS4_PIN, MPSSE_ACBUS4_OPEN_DRAIN, MPSSE_ACBUS4_IN_MODE, 4U);
	APPLY_EXT_PIN(MPSSE_ACBUS5_ENABLE, MPSSE_ACBUS5_PORT, MPSSE_ACBUS5_PIN, MPSSE_ACBUS5_OPEN_DRAIN, MPSSE_ACBUS5_IN_MODE, 5U);
	APPLY_EXT_PIN(MPSSE_ACBUS6_ENABLE, MPSSE_ACBUS6_PORT, MPSSE_ACBUS6_PIN, MPSSE_ACBUS6_OPEN_DRAIN, MPSSE_ACBUS6_IN_MODE, 6U);
	APPLY_EXT_PIN(MPSSE_ACBUS7_ENABLE, MPSSE_ACBUS7_PORT, MPSSE_ACBUS7_PIN, MPSSE_ACBUS7_OPEN_DRAIN, MPSSE_ACBUS7_IN_MODE, 7U);
}

static void apply_acbus_pins(int val, int dir)
{
	APPLY_EXT_PIN(MPSSE_ACBUS0_ENABLE, MPSSE_ACBUS0_PORT, MPSSE_ACBUS0_PIN, MPSSE_ACBUS0_OPEN_DRAIN, MPSSE_ACBUS0_IN_MODE, 0U);
	APPLY_EXT_PIN(MPSSE_ACBUS1_ENABLE, MPSSE_ACBUS1_PORT, MPSSE_ACBUS1_PIN, MPSSE_ACBUS1_OPEN_DRAIN, MPSSE_ACBUS1_IN_MODE, 1U);
	APPLY_EXT_PIN(MPSSE_ACBUS2_ENABLE, MPSSE_ACBUS2_PORT, MPSSE_ACBUS2_PIN, MPSSE_ACBUS2_OPEN_DRAIN, MPSSE_ACBUS2_IN_MODE, 2U);
	APPLY_EXT_PIN(MPSSE_ACBUS3_ENABLE, MPSSE_ACBUS3_PORT, MPSSE_ACBUS3_PIN, MPSSE_ACBUS3_OPEN_DRAIN, MPSSE_ACBUS3_IN_MODE, 3U);
	APPLY_EXT_PIN(MPSSE_ACBUS4_ENABLE, MPSSE_ACBUS4_PORT, MPSSE_ACBUS4_PIN, MPSSE_ACBUS4_OPEN_DRAIN, MPSSE_ACBUS4_IN_MODE, 4U);
	APPLY_EXT_PIN(MPSSE_ACBUS5_ENABLE, MPSSE_ACBUS5_PORT, MPSSE_ACBUS5_PIN, MPSSE_ACBUS5_OPEN_DRAIN, MPSSE_ACBUS5_IN_MODE, 5U);
	APPLY_EXT_PIN(MPSSE_ACBUS6_ENABLE, MPSSE_ACBUS6_PORT, MPSSE_ACBUS6_PIN, MPSSE_ACBUS6_OPEN_DRAIN, MPSSE_ACBUS6_IN_MODE, 6U);
	APPLY_EXT_PIN(MPSSE_ACBUS7_ENABLE, MPSSE_ACBUS7_PORT, MPSSE_ACBUS7_PIN, MPSSE_ACBUS7_OPEN_DRAIN, MPSSE_ACBUS7_IN_MODE, 7U);
}
#undef APPLY_EXT_PIN

#define READ_EXT_PIN(en, port, pin, bit_idx, out_val) \
	do { \
		if (en) { \
			(out_val) &= ~(1 << (bit_idx)); \
			if (GPIO_ReadInputDataBit((port), (pin)) != Bit_RESET) { \
				(out_val) |= (1 << (bit_idx)); \
			} \
		} \
	} while (0)

static int get_gpio(int id)
{
	int val = 0;

	if(id==1) {
		val = (acbus_val & acbus_dir) | ((~acbus_dir) & FTDI_ACBUS_COMPAT_MASK);
		READ_EXT_PIN(MPSSE_ACBUS0_ENABLE, MPSSE_ACBUS0_PORT, MPSSE_ACBUS0_PIN, 0U, val);
		READ_EXT_PIN(MPSSE_ACBUS1_ENABLE, MPSSE_ACBUS1_PORT, MPSSE_ACBUS1_PIN, 1U, val);
		READ_EXT_PIN(MPSSE_ACBUS2_ENABLE, MPSSE_ACBUS2_PORT, MPSSE_ACBUS2_PIN, 2U, val);
		READ_EXT_PIN(MPSSE_ACBUS3_ENABLE, MPSSE_ACBUS3_PORT, MPSSE_ACBUS3_PIN, 3U, val);
		READ_EXT_PIN(MPSSE_ACBUS4_ENABLE, MPSSE_ACBUS4_PORT, MPSSE_ACBUS4_PIN, 4U, val);
		READ_EXT_PIN(MPSSE_ACBUS5_ENABLE, MPSSE_ACBUS5_PORT, MPSSE_ACBUS5_PIN, 5U, val);
		READ_EXT_PIN(MPSSE_ACBUS6_ENABLE, MPSSE_ACBUS6_PORT, MPSSE_ACBUS6_PIN, 6U, val);
		READ_EXT_PIN(MPSSE_ACBUS7_ENABLE, MPSSE_ACBUS7_PORT, MPSSE_ACBUS7_PIN, 7U, val);
		return val;
	}

	if((TCK_PORT->INDR & (1<<GPIO_TCK)))
		val |= 0x01;
	if((TDI_PORT->INDR & (1<<GPIO_TDI)))
		val |= 0x02;
	if((TDO_PORT->INDR & (1<<GPIO_TDO)))
		val |= 0x04;
	if((TMS_PORT->INDR & (1<<GPIO_TMS)))
		val |= 0x08;

	val |= (adbus_val & adbus_dir & 0xF0);
	val |= ((~adbus_dir) & FTDI_ADBUS_COMPAT_MASK & 0xF0);

	READ_EXT_PIN(MPSSE_ADBUS4_ENABLE, MPSSE_ADBUS4_PORT, MPSSE_ADBUS4_PIN, 4U, val);
	READ_EXT_PIN(MPSSE_ADBUS5_ENABLE, MPSSE_ADBUS5_PORT, MPSSE_ADBUS5_PIN, 5U, val);
	READ_EXT_PIN(MPSSE_ADBUS6_ENABLE, MPSSE_ADBUS6_PORT, MPSSE_ADBUS6_PIN, 6U, val);
	READ_EXT_PIN(MPSSE_ADBUS7_ENABLE, MPSSE_ADBUS7_PORT, MPSSE_ADBUS7_PIN, 7U, val);
	return val;
}
#undef READ_EXT_PIN

/******************************************************************************/

#define INIT_EXT_PIN(en, rcc, port, pin, in_mode) \
	do { \
		if (en) { \
			GPIO_InitTypeDef gi = {0}; \
			RCC_APB2PeriphClockCmd((rcc), ENABLE); \
			gi.GPIO_Pin   = (pin); \
			gi.GPIO_Speed = GPIO_Speed_10MHz; \
			gi.GPIO_Mode  = (in_mode); \
			GPIO_Init((port), &gi); \
		} \
	} while (0)

int jtag_setup(void)
{
	adbus_val = 0x0B;
	adbus_dir = 0x0B;
	gpio_mode(TCK_GROUP, GPIO_TCK, DIR_OUT, 1); //  TCK: out
	gpio_mode(TDI_GROUP, GPIO_TDI, DIR_OUT, 1); //  TDI: out
	gpio_mode(TDO_GROUP, GPIO_TDO, DIR_IN , 1); //  TDO: in
	gpio_mode(TMS_GROUP, GPIO_TMS, DIR_OUT, 1); //  TMS: out

	INIT_EXT_PIN(MPSSE_ADBUS4_ENABLE, MPSSE_ADBUS4_RCC, MPSSE_ADBUS4_PORT, MPSSE_ADBUS4_PIN, MPSSE_ADBUS4_IN_MODE);
	INIT_EXT_PIN(MPSSE_ADBUS5_ENABLE, MPSSE_ADBUS5_RCC, MPSSE_ADBUS5_PORT, MPSSE_ADBUS5_PIN, MPSSE_ADBUS5_IN_MODE);
	INIT_EXT_PIN(MPSSE_ADBUS6_ENABLE, MPSSE_ADBUS6_RCC, MPSSE_ADBUS6_PORT, MPSSE_ADBUS6_PIN, MPSSE_ADBUS6_IN_MODE);
	INIT_EXT_PIN(MPSSE_ADBUS7_ENABLE, MPSSE_ADBUS7_RCC, MPSSE_ADBUS7_PORT, MPSSE_ADBUS7_PIN, MPSSE_ADBUS7_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS0_ENABLE, MPSSE_ACBUS0_RCC, MPSSE_ACBUS0_PORT, MPSSE_ACBUS0_PIN, MPSSE_ACBUS0_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS1_ENABLE, MPSSE_ACBUS1_RCC, MPSSE_ACBUS1_PORT, MPSSE_ACBUS1_PIN, MPSSE_ACBUS1_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS2_ENABLE, MPSSE_ACBUS2_RCC, MPSSE_ACBUS2_PORT, MPSSE_ACBUS2_PIN, MPSSE_ACBUS2_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS3_ENABLE, MPSSE_ACBUS3_RCC, MPSSE_ACBUS3_PORT, MPSSE_ACBUS3_PIN, MPSSE_ACBUS3_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS4_ENABLE, MPSSE_ACBUS4_RCC, MPSSE_ACBUS4_PORT, MPSSE_ACBUS4_PIN, MPSSE_ACBUS4_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS5_ENABLE, MPSSE_ACBUS5_RCC, MPSSE_ACBUS5_PORT, MPSSE_ACBUS5_PIN, MPSSE_ACBUS5_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS6_ENABLE, MPSSE_ACBUS6_RCC, MPSSE_ACBUS6_PORT, MPSSE_ACBUS6_PIN, MPSSE_ACBUS6_IN_MODE);
	INIT_EXT_PIN(MPSSE_ACBUS7_ENABLE, MPSSE_ACBUS7_RCC, MPSSE_ACBUS7_PORT, MPSSE_ACBUS7_PIN, MPSSE_ACBUS7_IN_MODE);

	return 0;
}
#undef INIT_EXT_PIN

int jtag_exit(void)
{
	adbus_dir = 0x08;
	gpio_mode(TCK_GROUP, GPIO_TCK, DIR_IN, 1);
	gpio_mode(TDI_GROUP, GPIO_TDI, DIR_IN, 1);
	gpio_mode(TDO_GROUP, GPIO_TDO, DIR_IN, 1);
	gpio_mode(TMS_GROUP, GPIO_TMS, DIR_OUT, 1);
	release_ext_mpsse_pins();

	return 0;
}


/******************************************************************************/


volatile int m_state;
static int m_cmd;
static int m_len;
static int m_slen;
static int m_div;
static uint8_t m_buf[4];

u8 (*jtag_trans_func)(u8 data, u16 bcnt, u16 delay);

int jtag_delay_value = 0;

static void jtag_set_delay(int div);

void mpsse_reset(void)
{
	m_state = MPSSE_IDLE;
	m_cmd = 0;
	m_len = 0;
	m_slen = 0;
	m_div = 0;
	m_ctrl = CTRL_DIV5;
	jtag_delay_value = 0;
	adbus_val = 0x0B;
	adbus_dir = 0x0B;
	acbus_val = 0xFF;
	acbus_dir = 0x00;
	release_ext_mpsse_pins();
	jtag_set_delay(0);
}

// freq = 6M/(1+div);
// div:  0: 6M
//       1: 3M
//       2: 2M
//       3: 1.5M
//       4: 1.2M
//       5: 1M
//  >5:  period = 43*delay + 140
//       1000*(div+1)/6 = 43*delay + 140;
//       delay = (160+1000*div)/258;
static uint8_t delay_6M[6] = {1, 5, 8, 12, 16, 20};

// freq = 30M/(1+div);
//       1000*(div+1)/30 = 43*delay + 140;
//       delay = (100*div-320)/129;
static uint8_t delay_30M[16] = {1, 1, 1, 1, 1, 2, 3, 4, 4, 5, 6, 7, 8, 8, 8, 9};

static uint8_t tck_fast_nops = 0; /* 0x4B 高速路径半周期微调 NOP 数，保证不超过目标 TCK 频率 */

#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
#if defined(JTAGATSPI3)
#define JTAG_HWSPI            SPI3
#define JTAG_SPI_DMA          DMA2
#define JTAG_SPI_RX_CH        DMA2_Channel1
#define JTAG_SPI_TX_CH        DMA2_Channel2
#define JTAG_SPI_DMA_CLR()    do { DMA2->INTFCR = DMA2_IT_GL1 | DMA2_IT_GL2; } while (0)
#define JTAG_SPI_RX_DONE()    ((DMA2->INTFR & DMA2_FLAG_TC1) != 0U)
#define JTAG_SPI_TX_DONE()    ((DMA2->INTFR & DMA2_FLAG_TC2) != 0U)
#define JTAG_SPI_CFG_REG      (GPIOC->CFGHR)
#define JTAG_SPI_PINS_MASK    0xFFF0F0FFU
#define JTAG_SPI_PINS_AF      0x000B0B00U
#define JTAG_SPI_SCK_MASK     0xFFFFF0FFU
#define JTAG_SPI_SCK_AF       0x00000B00U
#else
#define JTAG_HWSPI            SPI1
#define JTAG_SPI_DMA          DMA1
#define JTAG_SPI_RX_CH        DMA1_Channel2
#define JTAG_SPI_TX_CH        DMA1_Channel3
#define JTAG_SPI_DMA_CLR()    do { DMA1->INTFCR = DMA1_IT_GL2 | DMA1_IT_GL3; } while (0)
#define JTAG_SPI_RX_DONE()    ((DMA1->INTFR & DMA1_FLAG_TC2) != 0U)
#define JTAG_SPI_TX_DONE()    ((DMA1->INTFR & DMA1_FLAG_TC3) != 0U)
#define JTAG_SPI_CFG_REG      (GPIOA->CFGLR)
#define JTAG_SPI_PINS_MASK    0x0F0FFFFFU
#define JTAG_SPI_PINS_AF      0xB0B00000U
#define JTAG_SPI_SCK_MASK     0xFF0FFFFFU
#define JTAG_SPI_SCK_AF       0x00B00000U
#endif
static uint8_t spi_rx_buf[512];
static uint8_t spi_dummy_tx = 0xFF;
static uint16_t spi1_prescaler = SPI_BaudRatePrescaler_8; /* 默认 18 MHz (144MHz / 8) */
static uint8_t spi1_hw_ready = 1;

static void spi1_update_prescaler(uint32_t req_hz)
{
	/* 仅更新软件分频参数，不在此处改写硬件 CTLR1/SPE（避免 USBHS_IRQHandler 中
	 * USBD_EVENT_RESET -> mpsse_reset() 打断前台在途 SPI 传输）；下次 spi1_dma_burst()
	 * 入口直接比对硬件 CTLR1 并在空闲态安全重配。 */
	spi1_hw_ready = 1;
	if (req_hz >= 24000000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_4;   /* 36 MHz (@144MHz) */
	} else if (req_hz >= 12000000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_8;   /* 18 MHz */
	} else if (req_hz >= 6000000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_16;  /* 9 MHz */
	} else if (req_hz >= 3000000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_32;  /* 4.5 MHz */
	} else if (req_hz >= 1500000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_64;  /* 2.25 MHz */
	} else if (req_hz >= 750000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_128; /* 1.125 MHz */
	} else if (req_hz >= 375000U) {
		spi1_prescaler = SPI_BaudRatePrescaler_256; /* 562.5 kHz */
	} else {
		spi1_hw_ready = 0; /* 超低频回退 Bit-Bang */
	}
}

static void spi1_dma_burst(const uint8_t *tx_buf, uint8_t *rx_buf, uint16_t len, uint8_t lsb_first, uint8_t sck_only)
{
	/* 1. 保持 TCK=0 并复用常驻 SPI1 配置 (直接比对硬件 CTLR1/CTLR2，免疫 DAP/外部改写) */
	TCK_PORT->BCR = TCK_MASK;
	uint16_t want_ctlr1 = (uint16_t)(SPI_Mode_Master | SPI_DataSize_8b | SPI_CPOL_Low | SPI_CPHA_1Edge |
	                                 SPI_NSS_Soft | 0x0100U | spi1_prescaler |
	                                 (lsb_first ? SPI_FirstBit_LSB : SPI_FirstBit_MSB));
	if (JTAG_HWSPI->CTLR1 != (uint16_t)(want_ctlr1 | 0x0040U) || JTAG_HWSPI->CTLR2 != 0U) {
		JTAG_HWSPI->CTLR1 &= (uint16_t)(~0x0040U);
		JTAG_HWSPI->CTLR2 = 0;
		JTAG_HWSPI->CTLR1 = want_ctlr1;
		(void)JTAG_HWSPI->DATAR;
		(void)JTAG_HWSPI->STATR;
		JTAG_HWSPI->CTLR1 = (uint16_t)(want_ctlr1 | 0x0040U); /* SPE = 1，SPI 内部 SCK 锁定为低电平 */
	} else if (JTAG_HWSPI->STATR & (SPI_I2S_FLAG_RXNE | SPI_I2S_FLAG_OVR)) {
		(void)JTAG_HWSPI->DATAR;
		(void)JTAG_HWSPI->STATR;
	}

	/* 2. 快照 CFGLR/CFGHR 并切复用推挽 (0xB)，退出时单条 sw 精确恢复，保护 USART2/PA4/PA6 */
	uint32_t saved_cfg = JTAG_SPI_CFG_REG;
	if (sck_only) {
		JTAG_SPI_CFG_REG = (saved_cfg & JTAG_SPI_SCK_MASK) | JTAG_SPI_SCK_AF;
	} else {
		JTAG_SPI_CFG_REG = (saved_cfg & JTAG_SPI_PINS_MASK) | JTAG_SPI_PINS_AF;
	}

	/* 3. 高速短包 (>=9MHz 且 <=16B，如 ARM DAP 4B DR 扫描) 直接轮询；低速仍走 DMA+UART 轮询防 6Mbps UART 溢流 */
	if (len <= 16U && spi1_prescaler <= SPI_BaudRatePrescaler_16) {
		if (rx_buf != NULL) {
			if (len >= 2U && len <= 8U && spi1_prescaler <= SPI_BaudRatePrescaler_4) {
				/* 36 MHz 短包 2 帧在途背靠背流水线（4B 仅 ~0.89 us），直接写 PFIC 屏蔽 USBHS 防 RX OVR */
				usbhs_irq_mask_fast();
				JTAG_HWSPI->DATAR = tx_buf ? tx_buf[0] : spi_dummy_tx;
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0U) { }
				for (uint16_t i = 1; i < len; i++) {
					JTAG_HWSPI->DATAR = tx_buf ? tx_buf[i] : spi_dummy_tx;
					while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_RXNE) == 0U) { }
					rx_buf[i - 1] = (uint8_t)JTAG_HWSPI->DATAR;
				}
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_RXNE) == 0U) { }
				rx_buf[len - 1] = (uint8_t)JTAG_HWSPI->DATAR;
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_BSY) != 0U) { }
				usbhs_irq_unmask_fast();
			} else {
				for (uint16_t i = 0; i < len; i++) {
					uint8_t out_b = tx_buf ? tx_buf[i] : spi_dummy_tx;
					while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0U) { }
					JTAG_HWSPI->DATAR = out_b;
					while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_RXNE) == 0U) { }
					rx_buf[i] = (uint8_t)JTAG_HWSPI->DATAR;
				}
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0U) { }
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_BSY) != 0U) { }
			}
		} else {
			for (uint16_t i = 0; i < len; i++) {
				uint8_t out_b = tx_buf ? tx_buf[i] : spi_dummy_tx;
				while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0U) { }
				JTAG_HWSPI->DATAR = out_b;
			}
			while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0U) { }
			while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_BSY) != 0U) { }
		}

		TCK_PORT->BCR = TCK_MASK;
		JTAG_SPI_CFG_REG = saved_cfg;
		(void)JTAG_HWSPI->DATAR;
		(void)JTAG_HWSPI->STATR;
		return;
	}

	/* 3b. 长包 (>16 B) 或低速 SPI 走 DMA 并行收发，等待期间持续推进 Ch B UART DMA 防止并发溢流 */
	JTAG_SPI_TX_CH->CFGR = 0;
	JTAG_SPI_RX_CH->CFGR = 0;
	JTAG_SPI_DMA_CLR();

	if (rx_buf != NULL) {
		JTAG_SPI_RX_CH->PADDR = (uint32_t)&JTAG_HWSPI->DATAR;
		JTAG_SPI_RX_CH->MADDR = (uint32_t)rx_buf;
		JTAG_SPI_RX_CH->CNTR  = len;
		JTAG_SPI_RX_CH->CFGR  = DMA_DIR_PeripheralSRC | DMA_MemoryInc_Enable |
		                        DMA_PeripheralDataSize_Byte | DMA_MemoryDataSize_Byte |
		                        DMA_Priority_High;
		JTAG_HWSPI->CTLR2 |= SPI_I2S_DMAReq_Rx;
		JTAG_SPI_RX_CH->CFGR |= 0x0001U;
	}

	JTAG_SPI_TX_CH->PADDR = (uint32_t)&JTAG_HWSPI->DATAR;
	JTAG_SPI_TX_CH->MADDR = (uint32_t)(tx_buf ? tx_buf : &spi_dummy_tx);
	JTAG_SPI_TX_CH->CNTR  = len;
	JTAG_SPI_TX_CH->CFGR  = DMA_DIR_PeripheralDST |
	                        (tx_buf ? DMA_MemoryInc_Enable : DMA_MemoryInc_Disable) |
	                        DMA_PeripheralDataSize_Byte | DMA_MemoryDataSize_Byte |
	                        DMA_Priority_Medium;
	JTAG_HWSPI->CTLR2 |= SPI_I2S_DMAReq_Tx;
	JTAG_SPI_TX_CH->CFGR |= 0x0001U;

	/* 4. 等待 DMA 及 SPI 总线完全结束（等待期间持续推进 Ch B UART DMA 防止并发溢流） */
#if (FTDI_DEV != FT232H)
	extern void cdc_uart_poll(uint8_t busid);
#endif
	if (rx_buf != NULL) {
		while (!JTAG_SPI_RX_DONE()) {
#if (FTDI_DEV != FT232H)
			cdc_uart_poll(0);
#endif
		}
	} else {
		while (!JTAG_SPI_TX_DONE()) {
#if (FTDI_DEV != FT232H)
			cdc_uart_poll(0);
#endif
		}
	}
	while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_TXE) == 0) { }
	while ((JTAG_HWSPI->STATR & SPI_I2S_FLAG_BSY) != 0) { }

	/* 5. 先单条 sw 精确恢复 GPIO 推挽 (TCK=0)，再关 DMA，彻底消除 SCK 毛刺 */
	TCK_PORT->BCR = TCK_MASK;
	JTAG_SPI_CFG_REG = saved_cfg;

	JTAG_SPI_TX_CH->CFGR = 0;
	JTAG_SPI_RX_CH->CFGR = 0;
	JTAG_HWSPI->CTLR2 = 0;
	(void)JTAG_HWSPI->DATAR;
	(void)JTAG_HWSPI->STATR;
}
#endif

static void jtag_set_delay(int div)
{
	uint32_t base_hz = (m_ctrl & CTRL_DIV5) ? 6000000U : 30000000U;
	uint32_t req_hz = base_hz / (uint32_t)(1 + div);

	//时钟频率算法是 60M/((1+div)*2)或者12M（直接做分支比算数更快）
	if(m_ctrl&CTRL_DIV5){
		if(div<6){
			jtag_delay_value = delay_6M[div];
		}else{
			jtag_delay_value = (160 + 1000*div + 130)/258;
		}
	}else{
		if(div<16){
			jtag_delay_value = delay_30M[div];
		}else{
			jtag_delay_value = (100*div - 320 + 65)/129;
		}
	}

	if (req_hz >= 24000000U) {
		tck_fast_nops = 0;
	} else if (req_hz >= 12000000U) {
		tck_fast_nops = 2;
	} else if (req_hz >= 6000000U) {
		tck_fast_nops = (req_hz >= 8000000U) ? 4 : 7;
	} else if (req_hz >= 3000000U) {
		tck_fast_nops = 12;
	} else if (req_hz >= 1500000U) {
		tck_fast_nops = 24;
	} else if (req_hz >= 750000U) {
		tck_fast_nops = 48;
	} else {
		tck_fast_nops = 96;
	}

#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
	spi1_update_prescaler(req_hz);
#endif
}


#define MPSSE_FAST_DATA_BIT  (1U << 0) /* jtag_delay==1 && !LOOPBACK && (adbus_dir & 0x03)==0x03 */
#define MPSSE_FAST_TMS_BIT   (1U << 1) /* jtag_delay==1 && !LOOPBACK && (adbus_dir & 0x0B)==0x0B */
#define MPSSE_FAST_SPI_BIT   (1U << 2) /* spi1_hw_ready && !LOOPBACK && (adbus_dir & 0x03)==0x03 */

static inline uint8_t mpsse_compute_fast_env(void)
{
	if (m_ctrl & CTRL_LOOPBACK) {
		return 0U;
	}
	uint8_t mask = 0U;
	if ((adbus_dir & 0x03U) == 0x03U) {
		if (jtag_delay_value == 1) {
			mask |= MPSSE_FAST_DATA_BIT;
			if ((adbus_dir & 0x0BU) == 0x0BU) {
				mask |= MPSSE_FAST_TMS_BIT;
			}
		}
#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
		if (spi1_hw_ready) {
			mask |= MPSSE_FAST_SPI_BIT;
		}
#endif
	}
	return mask;
}

// +ve: 在clk上升沿将数据发出。对方将在下降沿看到数据。clk空闲时为高。---- --|__|-
// -ve: 在clk下降沿将数据发出。对方将在上升沿看到数据。clk空闲时为低。____ __|--|_
int mpsse_execute(uint8_t *req, int req_size)
{
	int rp = 0;
	int ftdi_io_value;
	uint8_t fast_env = mpsse_compute_fast_env();
	// DEBUG_PRINT("JTAG_EXEC: %d bytes\n", req_size);
	// 测试添加
	//TODO:单条命令是否可能拆包？如果不会，可以这样来改写保证至少一条命令执行完才会出现超时发送
	// while(rp<req_size){
	// 修复：如果是TRANSMIT且不需要写数据(CF_WTDI=0)，或者TCK_OUT状态，即使req数据耗尽也需要继续执行状态机
	while(rp<req_size || m_state==MPSSE_TCK_OUT_BITS || m_state==MPSSE_TCK_OUT_BYTES || ((m_state==MPSSE_TRANSMIT_BYTES||m_state==MPSSE_TRANSMIT_BITS )&& !(m_cmd&CF_WTDI)))
	{
		switch(m_state) 
		{
			case MPSSE_IDLE:
			{
					m_cmd = req[rp];
					rp++;
					MPSSE_DEBUG("I_C: %02x\n", m_cmd);
					if(m_cmd&0x80)
					{
						switch(m_cmd)
						{
							// 0x80 0x81 0x82 0x83 are used to set the initial direction and logic state of the pins when first entering MPSSE mode. --They are also use to set or read GPIO pins. 
							// Bit bang模式 , 准备写数据到JTAG IO  ,在单片机模拟中，MPSSE也是bitbang,所以这里不做额外处理。接下来的值是0xValue, 0xDirection
							case 0x80: /* Set Data bits LowByte ADBUS 7-0,  */
							case 0x82: /* Set Data bits HighByte ACBUS 7-0*/
								m_state = MPSSE_RCV0;
								break;
							case 0x81: // Read Data bits LowByte ,read the first 8 pin，单指令，立即执行
								ftdi_io_value = get_gpio(0);
								// ftdi_io_value= 0xde;//TODO:如果只是用于JTAG，这里读不读无所谓,测试过，就用这个返回值就行
								// DEBUG_PRINT("RIO: %02x\n", what);
								jtag_write(ftdi_io_value);
								break;
							case 0x83: // Read Data bits HighByte (ACBUS 7-0)
								jtag_write(get_gpio(1));
								break;
							// 环回测试指令
							case 0x84:
								m_ctrl |=  CTRL_LOOPBACK;
								fast_env = 0U;
								break;
							case 0x85:
								m_ctrl &= ~CTRL_LOOPBACK;
								fast_env = mpsse_compute_fast_env();
								break;
							case 0x86: // Set TCK div,FT2232D and FT232H/FT2232H/FT4232H
								m_state = MPSSE_RCV0;
								break;
							case 0x87: // Flush buffer to pc
								jtag_flush_resp(0);
								break;
							case 0x88: // Wait GPIOL1 high
								break;
							case 0x89: // Wait GPIOL1 low
								break;
							case 0x8a:
								m_ctrl &= ~CTRL_DIV5;
								jtag_set_delay(m_div);
								fast_env = mpsse_compute_fast_env();
								break;
							case 0x8b:
								m_ctrl |=  CTRL_DIV5;
								jtag_set_delay(m_div);
								fast_env = mpsse_compute_fast_env();
								break;
							case MPSSE_ENABLE_3PHASE_CLK:
								break;
							case MPSSE_DISABLE_3PHASE_CLK:
								break;
							case MPSSE_CLK_N_BIT_NO_DATA:
								m_state = MPSSE_RCV0;
								break;
							case MPSSE_CLK_N_BYTE_NO_DATA:
								m_state = MPSSE_RCV0;
								break;
							case MPSSE_CLK_CONT_WAIT_IO_HIGH:
								break;
							case MPSSE_CLK_CONT_WAIT_IO_LOW:
								break;
							case MPSSE_ENABLE_ADAPTIVE_CLK:
								break;
							case MPSSE_DISABLE_ADAPTIVE_CLK:
								break;
							case MPSSE_CLK_N_BYTE_WAIT_IO_HIGH:
							case MPSSE_CLK_N_BYTE_WAIT_IO_LOW:
							case MPSSE_FT232H_IO_DRIVE0_TRISTATE1:
								/* 必须消耗 2 字节参数，防止后续命令流错位 */
								m_state = MPSSE_RCV0;
								break;
							case 0xF0:
								/* 免驱带内管理指令 (5 字节魔术字: 版本查询 / 软触发进入 Bootloader) */
								m_slen = 0;
								m_state = MPSSE_CUSTOM_F0;
								break;
							default:
								jtag_write(MPSSE_BADCOMMAND_HEAD);
								jtag_write(m_cmd);
								led_notify_error();
								break;
						}
					}
					else 
					{
						if (fast_env != 0U) {
							switch (m_cmd) {
							/* 高频 0x4B (只写 TMS，不采 TDO) 内联快路径 + 连续 Run-Test/Idle (TMS=0) 合并加速 */
							case MPSSE_TMS_OUT_NEG_EDGE:
								if ((fast_env & MPSSE_FAST_TMS_BIT) && (rp + 1) < req_size && req[rp] <= 6U) {
									uint32_t bcnt = (uint32_t)req[rp++] + 1U;
									uint8_t wdata = req[rp++];
									set_tdi(wdata & 0x80U);
									if ((wdata & 0x7FU) == 0U) {
										TCK_PORT->BCR = TCK_MASK;
										TMS_PORT->BCR = TMS_MASK;
										while ((rp + 2) < req_size &&
										       req[rp] == MPSSE_TMS_OUT_NEG_EDGE &&
										       req[rp + 1] <= 6U &&
										       req[rp + 2] == wdata) {
											bcnt += (uint32_t)req[rp + 1] + 1U;
											rp += 3;
										}
#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
										if (bcnt >= 16U && (fast_env & MPSSE_FAST_SPI_BIT)) {
											uint16_t nbytes = (uint16_t)(bcnt >> 3);
											/* sck_only=1：仅切 SCK 至 SPI AF，TDI 保持静态 GPIO 电平零毛刺 */
											spi1_dma_burst(NULL, NULL, nbytes, 1, 1);
											bcnt &= 7U;
										}
#endif
										uint32_t nops = tck_fast_nops;
										if (nops == 0U) {
											while (bcnt--) {
												TCK_PORT->BCR = TCK_MASK;
												asm volatile ("nop\n\tnop");
												TCK_PORT->BSHR = TCK_MASK;
												asm volatile ("nop");
											}
										} else {
											while (bcnt--) {
												TCK_PORT->BCR = TCK_MASK;
												for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
												TCK_PORT->BSHR = TCK_MASK;
												for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
											}
										}
										TCK_PORT->BCR = TCK_MASK;
									} else {
										uint32_t nops = tck_fast_nops;
										uint8_t bits = wdata & 0x7FU;
										if (nops == 0U) {
											while (bcnt--) {
												TCK_PORT->BCR = TCK_MASK;
												if (bits & 0x01U) {
													TMS_PORT->BSHR = TMS_MASK;
												} else {
													TMS_PORT->BCR = TMS_MASK;
												}
												asm volatile ("nop\n\tnop");
												TCK_PORT->BSHR = TCK_MASK;
												bits >>= 1;
												asm volatile ("nop");
											}
										} else {
											while (bcnt--) {
												TCK_PORT->BCR = TCK_MASK;
												if (bits & 0x01U) {
													TMS_PORT->BSHR = TMS_MASK;
												} else {
													TMS_PORT->BCR = TMS_MASK;
												}
												for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
												TCK_PORT->BSHR = TCK_MASK;
												bits >>= 1;
												for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
											}
										}
										TCK_PORT->BCR = TCK_MASK;
									}
									goto mpsse_idle_done;
								}
								break;
#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
							/* 高频 0x19 / 0x39 / 0x3D (LSB 字节写/读写，整块在当前 USB 包内) 直接进常驻 SPI1 */
							case MPSSE_LSB_OUT_BYTE_NEG_EDGE:
							case MPSSE_LSB_RW_BYTE_POS_IN_NEG_OUT:
							case 0x3D:
								if ((fast_env & MPSSE_FAST_SPI_BIT) && (rp + 2) < req_size) {
									uint32_t blen = ((uint32_t)req[rp] | ((uint32_t)req[rp + 1] << 8)) + 1U;
									if (blen >= 4U && blen <= sizeof(spi_rx_buf) &&
									    (rp + 2 + (int)blen) <= req_size) {
										rp += 2;
										uint8_t *rx_ptr = (m_cmd & CF_RTDO) ? spi_rx_buf : NULL;
										spi1_dma_burst(&req[rp], rx_ptr, (uint16_t)blen, 1, 0);
										rp += (int)blen;
										if (rx_ptr != NULL) {
											if (blen == 4U) {
												jtag_write_bulk4_fast(spi_rx_buf);
											} else {
												jtag_write_bulk(spi_rx_buf, (int)blen);
											}
										}
										goto mpsse_idle_done;
									}
								}
								break;
#endif
							/* 高频 0x1B (LSB 位只写，不采 TDO) 内联快路径 */
							case MPSSE_LSB_OUT_BIT_NEG_EDGE:
								if ((fast_env & MPSSE_FAST_DATA_BIT) && (rp + 1) < req_size && req[rp] <= 7U) {
									uint32_t bcnt = (uint32_t)req[rp++] + 1U;
									uint8_t wdata = req[rp++];
									uint32_t nops = tck_fast_nops;
									if (nops == 0U) {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (wdata & 0x01U) {
												TDI_PORT->BSHR = TDI_MASK;
											} else {
												TDI_PORT->BCR = TDI_MASK;
											}
											asm volatile ("nop\n\tnop");
											TCK_PORT->BSHR = TCK_MASK;
											wdata >>= 1;
											asm volatile ("nop");
										}
									} else {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (wdata & 0x01U) {
												TDI_PORT->BSHR = TDI_MASK;
											} else {
												TDI_PORT->BCR = TDI_MASK;
											}
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
											TCK_PORT->BSHR = TCK_MASK;
											wdata >>= 1;
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
										}
									}
									TCK_PORT->BCR = TCK_MASK;
									goto mpsse_idle_done;
								}
								break;
							/* 高频 0x3B / 0x3F (LSB 位读写) 内联快路径 */
							case MPSSE_LSB_RW_BIT_POS_IN_NEG_OUT:
							case 0x3F:
								if ((fast_env & MPSSE_FAST_DATA_BIT) && (rp + 1) < req_size && req[rp] <= 7U) {
									uint32_t bcnt = (uint32_t)req[rp++] + 1U;
									uint8_t wdata = req[rp++];
									uint8_t rdata = 0U;
									uint32_t nops = tck_fast_nops;
									if (nops == 0U) {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (wdata & 0x01U) {
												TDI_PORT->BSHR = TDI_MASK;
											} else {
												TDI_PORT->BCR = TDI_MASK;
											}
											asm volatile ("nop\n\tnop");
											uint32_t tdo = TDO_PORT->INDR & (1U << GPIO_TDO);
											TCK_PORT->BSHR = TCK_MASK;
											rdata >>= 1;
											if (tdo) { rdata |= 0x80U; }
											wdata >>= 1;
											asm volatile ("nop");
										}
									} else {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (wdata & 0x01U) {
												TDI_PORT->BSHR = TDI_MASK;
											} else {
												TDI_PORT->BCR = TDI_MASK;
											}
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
											uint32_t tdo = TDO_PORT->INDR & (1U << GPIO_TDO);
											TCK_PORT->BSHR = TCK_MASK;
											rdata >>= 1;
											if (tdo) { rdata |= 0x80U; }
											wdata >>= 1;
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
										}
									}
									TCK_PORT->BCR = TCK_MASK;
									jtag_write_fast(rdata);
									goto mpsse_idle_done;
								}
								break;
							/* 高频 0x6B / 0x6F (TMS 位读写，bit7=TDI) 内联快路径 */
							case MPSSE_TMS_RW_NEG_OUT_POS_IN:
							case MPSSE_TMS_RW_NEG_OUT_NEG_IN:
								if ((fast_env & MPSSE_FAST_TMS_BIT) && (rp + 1) < req_size && req[rp] <= 6U) {
									uint32_t bcnt = (uint32_t)req[rp++] + 1U;
									uint8_t wdata = req[rp++];
									uint8_t bits = wdata & 0x7FU;
									uint8_t rdata = 0U;
									uint32_t nops = tck_fast_nops;
									set_tdi(wdata & 0x80U);
									if (nops == 0U) {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (bits & 0x01U) {
												TMS_PORT->BSHR = TMS_MASK;
											} else {
												TMS_PORT->BCR = TMS_MASK;
											}
											asm volatile ("nop\n\tnop");
											uint32_t tdo = TDO_PORT->INDR & (1U << GPIO_TDO);
											TCK_PORT->BSHR = TCK_MASK;
											rdata >>= 1;
											if (tdo) { rdata |= 0x80U; }
											bits >>= 1;
											asm volatile ("nop");
										}
									} else {
										while (bcnt--) {
											TCK_PORT->BCR = TCK_MASK;
											if (bits & 0x01U) {
												TMS_PORT->BSHR = TMS_MASK;
											} else {
												TMS_PORT->BCR = TMS_MASK;
											}
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
											uint32_t tdo = TDO_PORT->INDR & (1U << GPIO_TDO);
											TCK_PORT->BSHR = TCK_MASK;
											rdata >>= 1;
											if (tdo) { rdata |= 0x80U; }
											bits >>= 1;
											for (uint32_t d = 0; d < nops; d++) { asm volatile ("nop"); }
										}
									}
									TCK_PORT->BCR = TCK_MASK;
									jtag_write_fast(rdata);
									goto mpsse_idle_done;
								}
								break;
							default:
								break;
							}
						}
						jtag_trans_func = NULL;
						if (!(m_cmd & (CF_WTDI | CF_RTDO | CF_WTMS))) {
							jtag_write(MPSSE_BADCOMMAND_HEAD);
							jtag_write(m_cmd);
							break;
						}
						/* 统一边沿派发：写/读写/TMS 依据 CF_WCLK_F；纯读(0x20..0x2E) 依据 CF_RCLK_F */
						int clk_neg_out;
						if (m_cmd & (CF_WTDI | CF_WTMS)) {
							clk_neg_out = (m_cmd & CF_WCLK_F) ? 1 : 0;
						} else {
							clk_neg_out = (m_cmd & CF_RCLK_F) ? 0 : 1;
						}
						if (m_cmd & CF_WTMS) {
							if (clk_neg_out) {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_tms_0_c;
								#else
								jtag_trans_func = jtag_trans_tms_0;
								#endif
							} else {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_tms_1_c;
								#else
								jtag_trans_func = jtag_trans_tms_1;
								#endif
							}
						} else if (m_cmd & CF_LSB) {
							if (clk_neg_out) {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_lsb_0_c;
								#else
								jtag_trans_func = jtag_trans_lsb_0;
								#endif
							} else {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_lsb_1_c;
								#else
								jtag_trans_func = jtag_trans_lsb_1;
								#endif
							}
						} else {
							if (clk_neg_out) {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_msb_0_c;
								#else
								jtag_trans_func = jtag_trans_msb_0;
								#endif
							} else {
								#if (USE_C_JTAG==1)
								jtag_trans_func = jtag_trans_msb_1_c;
								#else
								jtag_trans_func = jtag_trans_msb_1;
								#endif
							}
						}

						// 新逻辑，直接switch，加强可读性//TODO:这个在Xilinx上不行
						// switch (m_cmd) {
						// 	// --- MSB First ---type==0x00
						// 	// Group 1: Output on Positive Edge (Bit 0 = 0) -> jtag_trans_msb_1
						// 	case MPSSE_MSB_OUT_BYTE_POS_EDGE:      // 0x10
						// 	case MPSSE_MSB_OUT_BIT_POS_EDGE:       // 0x12
						// 	case MPSSE_MSB_IN_BYTE_POS_EDGE:       // 0x20
						// 	case MPSSE_MSB_IN_BIT_POS_EDGE:        // 0x22
						// 	case MPSSE_MSB_RW_BYTE_NEG_IN_POS_OUT: // 0x34 (注意：这是 POS_OUT)
						// 	case MPSSE_MSB_RW_BIT_NEG_IN_POS_OUT:  // 0x36 (注意：这是 POS_OUT)
						// 		jtag_trans_func = jtag_trans_msb_1;
						// 		break;
						// 	// type==0x01
						// 	// Group 2: Output on Negative Edge (Bit 0 = 1) -> jtag_trans_msb_0
						// 	case MPSSE_MSB_OUT_BYTE_NEG_EDGE:      // 0x11
						// 	case MPSSE_MSB_OUT_BIT_NEG_EDGE:       // 0x13
						// 	case MPSSE_MSB_IN_BYTE_NEG_EDGE:       // 0x24
						// 	case MPSSE_MSB_IN_BIT_NEG_EDGE:        // 0x26
						// 	case MPSSE_MSB_RW_BYTE_POS_IN_NEG_OUT: // 0x31 (注意：这是 NEG_OUT)
						// 	case MPSSE_MSB_RW_BIT_POS_IN_NEG_OUT:  // 0x33 (注意：这是 NEG_OUT)
						// 		jtag_trans_func = jtag_trans_msb_0;
						// 		break;

						// 	// --- LSB First ---(type==0x08)
						// 	// Group 3: Output on Positive Edge (Bit 0 = 0) -> jtag_trans_lsb_1
						// 	case MPSSE_LSB_OUT_BYTE_POS_EDGE:      // 0x18
						// 	case MPSSE_LSB_OUT_BIT_POS_EDGE:       // 0x1A
						// 	case MPSSE_LSB_IN_BYTE_POS_EDGE:       // 0x28
						// 	case MPSSE_LSB_IN_BIT_POS_EDGE:        // 0x2A
						// 	case MPSSE_LSB_RW_BYTE_NEG_IN_POS_OUT: // 0x3C (注意：这是 POS_OUT)
						// 	case MPSSE_LSB_RW_BIT_NEG_IN_POS_OUT:  // 0x3E (注意：这是 POS_OUT)
						// 		jtag_trans_func = jtag_trans_lsb_1;
						// 		break;
						// 	//(type==0x09
						// 	// Group 4: Output on Negative Edge (Bit 0 = 1) -> jtag_trans_lsb_0
						// 	case MPSSE_LSB_OUT_BYTE_NEG_EDGE:      // 0x19
						// 	case MPSSE_LSB_OUT_BIT_NEG_EDGE:       // 0x1B
						// 	case MPSSE_LSB_IN_BYTE_NEG_EDGE:       // 0x2C
						// 	case MPSSE_LSB_IN_BIT_NEG_EDGE:        // 0x2E
						// 	case MPSSE_LSB_RW_BYTE_POS_IN_NEG_OUT: // 0x39 (注意：这是 NEG_OUT)
						// 	case MPSSE_LSB_RW_BIT_POS_IN_NEG_OUT:  // 0x3B (注意：这是 NEG_OUT)
						// 		jtag_trans_func = jtag_trans_lsb_0;
						// 		break;

						// 	// --- TMS Commands (Always LSB First logic-wise for JTAG) ---
						// 	case MPSSE_TMS_OUT_POS_EDGE:      // 0x4A
						// 	case MPSSE_TMS_RW_POS_OUT_POS_IN: // 0x6A
						// 	case MPSSE_TMS_RW_POS_OUT_NEG_IN: // 0x6E
						// 		jtag_trans_func = jtag_trans_tms_1;
						// 		break;

						// 	case MPSSE_TMS_OUT_NEG_EDGE:      // 0x4B
						// 	case MPSSE_TMS_RW_NEG_OUT_POS_IN: // 0x6B
						// 	case MPSSE_TMS_RW_NEG_OUT_NEG_IN: // 0x6F
						// 		jtag_trans_func = jtag_trans_tms_0;
						// 		break;

						// 	default:
						// 		break;
						// 	}

						if(jtag_trans_func==NULL){
							jtag_write(MPSSE_BADCOMMAND_HEAD);
							jtag_write(m_cmd);
						}
						else
						{
							m_state = MPSSE_RCV_LENGTH_L;
						}
					}
mpsse_idle_done:
					break;
			}
			case MPSSE_RCV0:
			{
				m_buf[0] = req[rp++];
				//这里这两个指令是只有一个参数的，所以直接在这里跳转
				if(m_cmd==MPSSE_CLK_N_BIT_NO_DATA){
					m_state = MPSSE_TCK_OUT_BITS;
					MPSSE_DEBUG("TCK_OUT\n");
				}
				else{
					m_state = MPSSE_RCV1;
					MPSSE_DEBUG("RCV1\n");
				}
				break;
			}
			case MPSSE_RCV1:
			{
				m_buf[1] = req[rp++];
				MPSSE_DEBUG("RCV1\n");
				switch (m_cmd) 
				{
					case MPSSE_SET_CLK_DIV:
						m_div = (m_buf[1]<<8) | m_buf[0];//计算分频值
						jtag_set_delay(m_div);
						fast_env = mpsse_compute_fast_env();
						#if (USE_HWSPI==1)
						//TODO:对于硬件SPI,应该在这里计算分频值
						#endif
						m_state = MPSSE_IDLE;
						break;
					case MPSSE_CLK_N_BYTE_NO_DATA:
					case MPSSE_CLK_N_BYTE_WAIT_IO_HIGH:
					case MPSSE_CLK_N_BYTE_WAIT_IO_LOW:
						m_state = MPSSE_TCK_OUT_BYTES;
						break;
					case MPSSE_FT232H_IO_DRIVE0_TRISTATE1:
						m_state = MPSSE_IDLE;
						break;
					case MPSSE_SET_DATA_BITS_HIGH_BYTE:
						set_gpio(1, m_buf[0], m_buf[1]);
						m_state = MPSSE_IDLE;
						break;
					case MPSSE_SET_DATA_BITS_LOW_BYTE:
						set_gpio(0, m_buf[0], m_buf[1]);
						fast_env = mpsse_compute_fast_env();
						m_state = MPSSE_IDLE;
						break;
					default:
						m_state = MPSSE_IDLE;
						break;
				}
				break;
			}
			case MPSSE_RCV_LENGTH_L:
			{
				MPSSE_DEBUG("R_L_L\n");
				m_len = req[rp++];
				if(m_cmd&CF_WTMS)
				{
					m_state = MPSSE_TMS_OUT;//T实际上TMS只有bit传输，不用判断是不是BIT,直接跳转就行//NOTE:已经检查，注意
				}
				else
				{
					if(m_cmd&CF_BIT)
					{
						m_state = MPSSE_TRANSMIT_BITS;
					}
					else //bytes命令都需要接收两个字节的长度
					{
						m_state = MPSSE_RCV_LENGTH_H;
					}
				}
				break;
			}
			case MPSSE_RCV_LENGTH_H:
			{
				MPSSE_DEBUG("R_L_H\n");
				m_len |= (req[rp++]<<8);
				m_slen = m_len;// TODO:放在这里怪怪的
				m_state = MPSSE_TRANSMIT_BYTES;
				break;
			}
			case MPSSE_TRANSMIT_BYTES:
			{
				MPSSE_DEBUG("M_TT\n");
				#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
				/* 仅对 Mode 0 (CPOL=0, CPHA=0: -ve写 / +ve读) 且非回环、引脚方向合法、频率>=375kHz 且 >=4B 走硬件 SPI+DMA */
				uint8_t req_dir = (m_cmd & CF_WTDI) ? 0x03U : 0x01U;
				int use_spi_mode0 = spi1_hw_ready && !(m_ctrl & CTRL_LOOPBACK) &&
				                    ((adbus_dir & req_dir) == req_dir) &&
				                    ((m_cmd & CF_WTDI) ? ((m_cmd & CF_WCLK_F) != 0) : ((m_cmd & CF_RCLK_F) == 0));
				if (use_spi_mode0) {
					int rem = m_len + 1;
					int chunk;
					if (m_cmd & CF_WTDI) {
						int avail = req_size - rp;
						chunk = (rem < avail) ? rem : avail;
					} else {
						chunk = (rem < (int)sizeof(spi_rx_buf)) ? rem : (int)sizeof(spi_rx_buf);
					}
					if (chunk >= 4) {
						const uint8_t *tx_ptr = (m_cmd & CF_WTDI) ? &req[rp] : NULL;
						uint8_t *rx_ptr = (m_cmd & CF_RTDO) ? spi_rx_buf : NULL;
						uint8_t lsb_first = (m_cmd & CF_LSB) ? 1 : 0;
						uint8_t sck_only = (m_cmd & CF_WTDI) ? 0U : 1U;
						spi1_dma_burst(tx_ptr, rx_ptr, (uint16_t)chunk, lsb_first, sck_only);
						if (m_cmd & CF_WTDI) {
							rp += chunk;
						}
						if (m_cmd & CF_RTDO) {
							jtag_write_bulk(spi_rx_buf, chunk);
						}
						if (chunk >= rem) {
							m_len = 0;
							m_state = MPSSE_IDLE;
						} else {
							m_len -= chunk;
						}
						break;
					}
				}
				#endif
				{
					u8 wdata = 0xff;
					u8 rdata;
					if(m_cmd&CF_WTDI){
						wdata = req[rp++];
					}
					rdata = jtag_trans_func(wdata, 8, jtag_delay_value);
					if(m_cmd&CF_RTDO){
						jtag_write(rdata);
					}
					if(m_len==0)
					{
						m_state = MPSSE_IDLE;
					}
					m_len -= 1;
					/* 低速 TCK (<=~1.5 MHz) 位翻转长包期间推进软定时器/latency_timer/UART 并响应 EP0 复位/切模式中止 */
					if (jtag_delay_value >= 16) {
						extern void soft_timer_task(void);
						extern void ftdi_timer_handle(void);
						extern int ftdi_jtag_ctrl_pending(void);
						soft_timer_task();
						ftdi_timer_handle();
#if (FTDI_DEV != FT232H)
						extern void cdc_uart_poll(uint8_t busid);
						cdc_uart_poll(0);
#endif
						if (ftdi_jtag_ctrl_pending()) {
							m_state = MPSSE_IDLE;
							return req_size;
						}
					}
				}
				break;
			}
			case MPSSE_TRANSMIT_BITS: //数据传输阶段//TODO:应该区分BIT传输和byte传输，这里先用位判断，后面修改
			{
				MPSSE_DEBUG("M_TB\n");
				uint16_t bcnt = m_len+1;
				u8 wdata = 0xff;
				u8 rdata;
				if(m_cmd&CF_WTDI)//如果需要写入,则获取当前数据
				{ 
					wdata = req[rp++];
				}
				rdata = jtag_trans_func(wdata, bcnt, jtag_delay_value);//可以考虑优化不读指令的函数，去掉里面的读操作//不写指令去掉里面的写操作
				if(m_cmd&CF_RTDO){
					jtag_write(rdata);
				}
				m_state = MPSSE_IDLE;//比特类型的命令这个阶段就执行完了）
				break;
			}
			case MPSSE_TMS_OUT: //TMS指令只有 LSB first ，只有bit传输
			{
				//TMS bytes实际传输的是BIT,长度为1-7
				//TODO:可以考虑优化不读指令去掉里面的读操作，需要区分函数//这个影响很低，优先级放底
				MPSSE_DEBUG("TMS_OUT\n");
				int bcnt = m_len+1;
				int wdata = req[rp++];
				int rdata;
				set_tdi(wdata&0x80);
				rdata = jtag_trans_func(wdata & 0x7FU, bcnt, jtag_delay_value); //TODO：不区分，都按照读来做
				if(m_cmd&CF_RTDO){ //非读指令就不回传
					jtag_write(rdata);
				}
				m_state = MPSSE_IDLE;
				break;
			}
			case MPSSE_TCK_OUT_BITS:
			{
				MPSSE_DEBUG("TCK_BOUT\n");
				m_len = m_buf[0]+1;

				for(int i=0; i<m_len; i++){
					set_tck(0);
					for(int j=0; j<jtag_delay_value; j++){
						asm volatile ("nop");
						asm volatile ("nop");
					}
					set_tck(1);
					for(int j=0; j<jtag_delay_value; j++){
						asm volatile ("nop");
						asm volatile ("nop");
					}
				}
				set_tck(0);
				m_state = MPSSE_IDLE;
				break;
			}
			case MPSSE_TCK_OUT_BYTES:
			{
				MPSSE_DEBUG("TCK_TOUT\n");
				m_len = (m_buf[1]<<8) | m_buf[0];
				m_len += 1;
				extern void soft_timer_task(void);
				extern void ftdi_timer_handle(void);
				extern int ftdi_jtag_ctrl_pending(void);
#if (FTDI_DEV != FT232H)
				extern void cdc_uart_poll(uint8_t busid);
#endif
				int aborted = 0;
#if (USE_HWSPI == 1) && (defined(JTAGATSPI1) || defined(JTAGATSPI3))
				if (spi1_hw_ready && ((adbus_dir & 0x01U) != 0U)) {
					int rem = m_len;
					while (rem > 0) {
						uint16_t chunk = (rem > 512) ? 512U : (uint16_t)rem;
						spi1_dma_burst(NULL, NULL, chunk, 1, 1);
						rem -= chunk;
						if (rem > 0) {
							soft_timer_task();
							ftdi_timer_handle();
#if (FTDI_DEV != FT232H)
							cdc_uart_poll(0);
#endif
							if (ftdi_jtag_ctrl_pending()) {
								aborted = 1;
								break;
							}
						}
					}
					m_state = MPSSE_IDLE;
					if (aborted) {
						return req_size;
					}
					break;
				}
#endif
				for(int i=0; i<8*m_len; i++){
					if ((i & 31) == 0) {
						soft_timer_task();
						ftdi_timer_handle();
#if (FTDI_DEV != FT232H)
						cdc_uart_poll(0);
#endif
						if (ftdi_jtag_ctrl_pending()) {
							aborted = 1;
							break;
						}
					}
					set_tck(0);
					for(int j=0; j<jtag_delay_value; j++){
						asm volatile ("nop");
						asm volatile ("nop");
					}
					set_tck(1);
					for(int j=0; j<jtag_delay_value; j++){
						asm volatile ("nop");
						asm volatile ("nop");
					}
				}
				set_tck(0);
				m_state = MPSSE_IDLE;
				if (aborted) {
					return req_size;
				}
				break;
			}
			case MPSSE_CUSTOM_F0:
			{
				m_buf[m_slen++] = req[rp++];
				if (m_slen >= 4) {
					if (m_buf[0] == 0x5AU && m_buf[1] == 0xA5U &&
					    m_buf[2] == 0x1FU && m_buf[3] == 0x00U) {
						/* 查询 App + Bootloader 版本与硬件配置标志 (16 字节响应) */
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
						uint8_t resp[16] = {
							0xACU, 0xF0U,
							(uint8_t)APP_VER_MAJOR, (uint8_t)APP_VER_MINOR, (uint8_t)APP_VER_PATCH,
							bl_maj, bl_min, bl_pat,
							hw_flags, extra_intf,
							(uint8_t)(uid_h >> 24), (uint8_t)(uid_h >> 16),
							(uint8_t)(uid_h >> 8),  (uint8_t)(uid_h),
							(uint8_t)(g_usb_mps == USB_HS_PACKET_SIZE ? 1U : 0U),
							0x55U
						};
						jtag_write_bulk(resp, sizeof(resp));
						jtag_flush_resp(0);
					} else if (m_buf[0] == 0x5AU && m_buf[1] == 0xA5U &&
					           m_buf[2] == 0xB0U && m_buf[3] == 0x07U) {
						/* 免驱软触发进入 Bootloader (先回 4 字节 ACK 再延迟 30 ms 复位) */
						uint8_t ack[4] = { 0xACU, 0xB0U, 0x07U, 0x55U };
						jtag_write_bulk(ack, sizeof(ack));
						jtag_flush_resp(0);
						ftdi_request_bootloader_jump();
					} else {
						jtag_write(MPSSE_BADCOMMAND_HEAD);
						jtag_write(0xF0U);
						led_notify_error();
					}
					m_state = MPSSE_IDLE;
				}
				break;
			}
			default:
				break;
		}
		if(m_state==MPSSE_ERROR) //TODO:也没啥场景会进ERROR
		{
			MPSSE_DEBUG("ER\n");
			m_state = MPSSE_IDLE;
			break;
		}
	}
	return rp;
}


/******************************************************************************/


