#ifndef __FTDI_MPSSE_H__
#define __FTDI_MPSSE_H__
// MPSSE命令字节 (通过Bulk OUT端点发送)

// 通用定义 - 错误指令响应
#define MPSSE_BADCOMMAND_HEAD           0xFA  // 错误指令头部，后跟错误指令字节

// 通用定义 - GPIO高低字节操作 (MPSSE/MCU模式通用)
#define MPSSE_SET_DATA_BITS_LOW_BYTE    0x80  // 设置低字节(ADBUS7-0)引脚方向和电平, 后跟Value+Direction
#define MPSSE_GET_DATA_BITS_LOW_BYTE    0x81  // 读取低字节(ADBUS7-0)引脚状态，返回1字节
#define MPSSE_SET_DATA_BITS_HIGH_BYTE   0x82  // 设置高字节(ACBUS7-0)引脚方向和电平, 后跟Value+Direction
#define MPSSE_GET_DATA_BITS_HIGH_BYTE   0x83  // 读取高字节(ACBUS7-0)引脚状态，返回1字节

// 通用定义 - 环回测试指令
#define MPSSE_LOOPBACK_ENABLE           0x84  // 启用环回，TDI/DO与TDO/DI内部连接
#define MPSSE_LOOPBACK_DISABLE          0x85  // 禁用环回，断开TDI/DO与TDO/DI内部连接

// 通用定义 - 时钟分频设置 (FT2232D/FT232H/FT2232H/FT4232H通用，后跟ValueL+ValueH)
// #define MPSSE_SET_TCK_DIV             0x86   /* FT2232D Only.[0x86,0xValueL,0xValueH];   TCK/SK period = 12MHz / (( 1 +[(0xValueH * 256) OR 0xValueL] ) * 2) ,example : 0x0000 -> 6MHz */ 
/*FT232H/FT2232H/FT4232H [0x86,0xValueL,0xValueH]  ;TCK period = 60MHz  /  (( 1 +[ (0xValueH * 256) OR 0xValueL] ) * 2)，example : 0x0000 -> 30MHz  */ 
#define MPSSE_SET_CLK_DIV             0x86  // 和上面那个一样的设置TCK/SK时钟分频，FT2232D基于12MHz，FT232H可切换60/12MHz，如果要兼容FT2232D，就使用0x8B开启5分频就得到了12M时钟

// 通用定义 - 缓冲区与IO等待指令 (MPSSE/MCU模式通用)
#define MPSSE_SEND_IMMEDIATE          0x87  // 立即刷新缓冲区数据回传至PC
#define MPSSE_WAIT_ON_HIGH            0x88  // 等待高电平 //wait until GPIOL1 (JTAG) or I/O1 (CPU) is high
#define MPSSE_WAIT_ON_LOW             0x89  // 等待低电平 //wait until GPIOL1 (JTAG) or I/O1 (CPU) is low.

// -------------------------- 数据移位指令 - MSB优先 --------------------------
// 仅输出，无读取
#define MPSSE_MSB_OUT_BYTE_POS_EDGE     0x10  // 字节输出，上升沿，MSB优先，无读取(CLK初始1)
#define MPSSE_MSB_OUT_BYTE_NEG_EDGE     0x11  // 字节输出，下降沿，MSB优先，无读取(CLK初始0)
#define MPSSE_MSB_OUT_BIT_POS_EDGE      0x12  // 位输出，上升沿，MSB优先，无读取(CLK初始1)
#define MPSSE_MSB_OUT_BIT_NEG_EDGE      0x13  // 位输出，下降沿，MSB优先，无读取(CLK初始0)
// 仅读取，无输出
#define MPSSE_MSB_IN_BYTE_POS_EDGE      0x20  // 字节读取，上升沿，MSB优先，无输出
#define MPSSE_MSB_IN_BYTE_NEG_EDGE      0x24  // 字节读取，下降沿，MSB优先，无输出
#define MPSSE_MSB_IN_BIT_POS_EDGE       0x22  // 位读取，上升沿，MSB优先，无输出
#define MPSSE_MSB_IN_BIT_NEG_EDGE       0x26  // 位读取，下降沿，MSB优先，无输出
// 同时读写
#define MPSSE_MSB_RW_BYTE_POS_IN_NEG_OUT 0x31 // 字节同时读写，读上升沿/写下降沿，MSB优先
#define MPSSE_MSB_RW_BYTE_NEG_IN_POS_OUT 0x34 // 字节同时读写，读下降沿/写上升沿，MSB优先
#define MPSSE_MSB_RW_BIT_POS_IN_NEG_OUT  0x33 // 位同时读写，读上升沿/写下降沿，MSB优先
#define MPSSE_MSB_RW_BIT_NEG_IN_POS_OUT  0x36 // 位同时读写，读下降沿/写上升沿，MSB优先

// -------------------------- 数据移位指令 - LSB优先 --------------------------
// 仅输出，无读取
#define MPSSE_LSB_OUT_BYTE_POS_EDGE     0x18  // 字节输出，上升沿，LSB优先，无读取(CLK初始1)
#define MPSSE_LSB_OUT_BYTE_NEG_EDGE     0x19  // 字节输出，下降沿，LSB优先，无读取(CLK初始0)
#define MPSSE_LSB_OUT_BIT_POS_EDGE      0x1A  // 位输出，上升沿，LSB优先，无读取(CLK初始1)
#define MPSSE_LSB_OUT_BIT_NEG_EDGE      0x1B  // 位输出，下降沿，LSB优先，无读取(CLK初始0)
// 仅读取，无输出
#define MPSSE_LSB_IN_BYTE_POS_EDGE      0x28  // 字节读取，上升沿，LSB优先，无输出
#define MPSSE_LSB_IN_BYTE_NEG_EDGE      0x2C  // 字节读取，下降沿，LSB优先，无输出
#define MPSSE_LSB_IN_BIT_POS_EDGE       0x2A  // 位读取，上升沿，LSB优先，无输出
#define MPSSE_LSB_IN_BIT_NEG_EDGE       0x2E  // 位读取，下降沿，LSB优先，无输出
// 同时读写
#define MPSSE_LSB_RW_BYTE_POS_IN_NEG_OUT 0x39 // 字节同时读写，读上升沿/写下降沿，LSB优先
#define MPSSE_LSB_RW_BYTE_NEG_IN_POS_OUT 0x3C // 字节同时读写，读下降沿/写上升沿，LSB优先
#define MPSSE_LSB_RW_BIT_POS_IN_NEG_OUT  0x3B // 位同时读写，读上升沿/写下降沿，LSB优先
#define MPSSE_LSB_RW_BIT_NEG_IN_POS_OUT  0x3E // 位同时读写，读下降沿/写上升沿，LSB优先

// -------------------------- TMS指令 (JTAG专用) --------------------------
// 仅写TMS，无读取
#define MPSSE_TMS_OUT_POS_EDGE          0x4A  // TMS位输出，上升沿，无读取(CLK初始1)
#define MPSSE_TMS_OUT_NEG_EDGE          0x4B  // TMS位输出，下降沿，无读取(CLK初始0)
// 写TMS同时读取TDO
#define MPSSE_TMS_RW_POS_OUT_POS_IN     0x6A  // TMS写上升沿，TDO读上升沿
#define MPSSE_TMS_RW_NEG_OUT_POS_IN     0x6B  // TMS写下降沿，TDO读上升沿
#define MPSSE_TMS_RW_POS_OUT_NEG_IN     0x6E  // TMS写上升沿，TDO读下降沿
#define MPSSE_TMS_RW_NEG_OUT_NEG_IN     0x6F  // TMS写下降沿，TDO读下降沿

// -------------------------- CPU主机总线仿真模式指令 --------------------------
#define MPSSE_CPU_READ_SHORT_ADDR       0x90  // 短地址读取，后跟低地址，返回1字节
#define MPSSE_CPU_READ_EXT_ADDR         0x91  // 扩展地址读取，后跟高地址+低地址，返回1字节
#define MPSSE_CPU_WRITE_SHORT_ADDR      0x92  // 短地址写入，后跟低地址+数据
#define MPSSE_CPU_WRITE_EXT_ADDR        0x93  // 扩展地址写入，后跟高地址+低地址+数据

// -------------------------- FT232H/FT2232H/FT4232H 专属指令 --------------------------
#define MPSSE_DISABLE_CLK_DIV5          0x8A  // 禁用5分频，时钟基频切换为60MHz
#define MPSSE_ENABLE_CLK_DIV5           0x8B  // 启用5分频，时钟基频切换为12MHz(兼容FT2232D)
#define MPSSE_ENABLE_3PHASE_CLK         0x8C  // 启用三相数据时钟(支持I2C)
#define MPSSE_DISABLE_3PHASE_CLK        0x8D  // 禁用三相数据时钟，恢复默认两相
#define MPSSE_CLK_N_BIT_NO_DATA         0x8E  // 无数据传输，仅产生n个时钟脉冲(1-8位，后跟Length)
#define MPSSE_CLK_N_BYTE_NO_DATA        0x8F  // 无数据传输，仅产生n*8个时钟脉冲(后跟LengthL+LengthH)
#define MPSSE_CLK_CONT_WAIT_IO_HIGH     0x94  // 持续产生时钟，直到GPIOL1/I/O1为高
#define MPSSE_CLK_CONT_WAIT_IO_LOW      0x95  // 持续产生时钟，直到GPIOL1/I/O1为低
#define MPSSE_ENABLE_ADAPTIVE_CLK       0x96  // 启用自适应时钟(ARM JTAG专用，依赖RTCK,从GPIOL3输入，需要一个额外的输入引脚)
#define MPSSE_DISABLE_ADAPTIVE_CLK      0x97  // 禁用自适应时钟
#define MPSSE_CLK_N_BYTE_WAIT_IO_HIGH   0x9C  // 产生n*8个时钟或直到GPIOL1为高(满足其一即停止)
#define MPSSE_CLK_N_BYTE_WAIT_IO_LOW    0x9D  // 产生n*8个时钟或直到GPIOL1为低(满足其一即停止)

// -------------------------- FT232H 专属指令 (I2C专用) --------------------------
#define MPSSE_FT232H_IO_DRIVE0_TRISTATE1 0x9E // IO仅驱动0，输出1时为高阻态，后跟低字节+高字节使能

//TODO:迁移的,可能改成枚举更好
#define MPSSE_IDLE              0
#define MPSSE_RCV_LENGTH_L      1
#define MPSSE_RCV_LENGTH_H      2
#define MPSSE_TRANSMIT_BITS     3
#define MPSSE_TRANSMIT_BYTES    9
#define MPSSE_TMS_OUT           4
#define MPSSE_TCK_OUT_BITS           5
#define MPSSE_TCK_OUT_BYTES           10
#define MPSSE_RCV0              6
#define MPSSE_RCV1              7
#define MPSSE_ERROR             8
#define MPSSE_CUSTOM_F0         11





#define CF_WCLK_F    0x01
#define CF_BIT       0x02
#define CF_RCLK_F    0x04
#define CF_LSB       0x08
#define CF_WTDI      0x10
#define CF_RTDO      0x20
#define CF_WTMS      0x40

#define CTRL_LOOPBACK  0x01
#define CTRL_DIV5      0x02
#define CTRL_PHASE3    0x04
#define CTRL_RTCK      0x08

#ifndef __ASSEMBLY__
void mpsse_purge_tx(void);
void mpsse_reset(void);
#endif

#endif //__FTDI_MPSSE_H__