#ifndef _FTDI_DEV_CFG_H_
#define _FTDI_DEV_CFG_H_


/*下面是用户编辑的内容,用来切换模拟的设备*/
#define FTDI_DEV FT2232H
// #define FTDI_DEV FT232H
// #define FTDI_DEV FT4232H
// #define FTDI_DEV FT2232D

// 注意，FT232H不支持93C46；FT2232H 可用 93C46
#if (FTDI_DEV == FT2232H)
#define EEPROM EEPROM_93C46
#else
#define EEPROM EEPROM_93C56
#endif

//这个是BUFFER深度，实际上没啥影响。。。够用可以设置小一点,也不用一样//TODO:试试
#define USER_BUFFER_SETTING 1   //TODO:缓冲区改成2K 2K之后XIlinx会卡死在0x87

//------------固定宏定义，用于后面的切换判断--------------
#define FT232H 0
#define FT2232H 1
#define FT4232H 2

#define EEPROM_93C46 0
#define EEPROM_93C56 1
#define EEPROM_93C66 2
// /------------------------------------




// ------------下面都是根据上面的宏定义自动切换的-----------------

#if (USER_BUFFER_SETTING)
    #define TXBUFFER_SIZE 512
    #define RXBUFFER_SIZE 2048
#else
    //下面是按照数据手册设置的
    #if (FTDI_DEV==FT2232H)
    #define TXBUFFER_SIZE 4096
    #define RXBUFFER_SIZE 4096
    #elif (FTDI_DEV==FT232H)
    #define TXBUFFER_SIZE 2048
    #define RXBUFFER_SIZE 2048
    #elif (FTDI_DEV==FT4232H)
    #define TXBUFFER_SIZE 1024
    #define RXBUFFER_SIZE 1024
    #elif (FTDI_DEV==FT2232D)
    #define TXBUFFER_SIZE 128
    #define RXBUFFER_SIZE 384
    #endif
#endif

#if (FTDI_DEV == FT2232H)
#define USBD_PID           FT2232H_PID
#define USBD_BCDD		   FT2232H_BCDD	
#elif (FTDI_DEV == FT232H)
#define USBD_PID           FT232H_PID
#define USBD_BCDD		   FT232H_BCDD	
#endif

#if (EEPROM == EEPROM_93C46)
#define EEPROM_WORD_LEN 0x40 //93c56是0x80,93c46是0x40,93cc66是0x100,高的可以直接兼容低的
#elif  (EEPROM == EEPROM_93C56)
#define EEPROM_WORD_LEN 0x80 //93c56是0x80,93c46是0x40,93cc66是0x100,高的可以直接兼容低的
#elif (EEPROM == EEPROM_93C66)
#define EEPROM_WORD_LEN 0x100 //93c56是0x80,93c46是0x40,93cc66是0x100,高的可以直接兼容低的
#else
#define EEPROM_WORD_LEN 0x100 //93c56是0x80,93c46是0x40,93cc66是0x100,高的可以直接兼容低的
#endif


#endif //_FTDI_DEV_CFG_H_