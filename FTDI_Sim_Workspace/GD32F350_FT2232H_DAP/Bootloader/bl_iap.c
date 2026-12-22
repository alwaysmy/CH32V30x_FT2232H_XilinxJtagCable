#include "bl_iap.h"
#include <string.h>

static uint32_t s_program_addr = USER_FLASH_BASE;
static uint32_t s_verify_addr  = USER_FLASH_BASE;
static uint32_t s_code_len     = 0U;
static uint8_t  s_verify_started = 0U;

/* 1024 B GD32F350 page buffer + 64 B overflow room for 62 B USB chunks */
static uint8_t  s_page_buf[GD32_FLASH_PAGE_SIZE + USBD_IAP_PACKET_SIZE] __attribute__((aligned(4)));

volatile uint8_t g_iap_end_flag = 0U;

static inline void bl_bkp_unlock(void)
{
    RCU_APB1EN |= RCU_APB1EN_PMUEN;
    PMU_CTL |= PMU_CTL_BKPWEN;
}

uint16_t bl_bkp_read_dr1(void)
{
    bl_bkp_unlock();
    return (uint16_t)(RTC_BKP0 & 0xFFFFU);
}

uint16_t bl_bkp_read_dr2(void)
{
    bl_bkp_unlock();
    return (uint16_t)(RTC_BKP1 & 0xFFFFU);
}

void bl_bkp_write_dr1(uint16_t val)
{
    bl_bkp_unlock();
    RTC_BKP0 = (uint32_t)val;
}

void bl_bkp_write_dr2(uint16_t val)
{
    bl_bkp_unlock();
    RTC_BKP1 = (uint32_t)val;
}

void bl_iap_reset_state(void)
{
    s_program_addr   = USER_FLASH_BASE;
    s_verify_addr    = USER_FLASH_BASE;
    s_code_len       = 0U;
    s_verify_started = 0U;
    g_iap_end_flag   = 0U;
}

static uint8_t bl_flash_write_page(uint32_t addr, const uint8_t *buf)
{
    if ((addr < USER_FLASH_BASE) ||
        ((addr + GD32_FLASH_PAGE_SIZE) > USER_FLASH_END) ||
        ((addr & (GD32_FLASH_PAGE_SIZE - 1U)) != 0U)) {
        return ERR_ERROR;
    }

    bl_fwdgt_reload();

    fmc_unlock();
    fmc_flag_clear(FMC_FLAG_END | FMC_FLAG_WPERR | FMC_FLAG_PGERR);

    if (fmc_page_erase(addr) != FMC_READY) {
        fmc_lock();
        return ERR_ERROR;
    }

    for (uint32_t off = 0U; off < GD32_FLASH_PAGE_SIZE; off += 4U) {
        uint32_t word;
        memcpy(&word, buf + off, 4U);
        if (word != 0xFFFFFFFFU) {
            if (fmc_word_program(addr + off, word) != FMC_READY) {
                fmc_lock();
                return ERR_ERROR;
            }
        }
    }

    fmc_lock();
    bl_fwdgt_reload();
    return ERR_SUCCESS;
}

static uint8_t bl_iap_flush_pending_page(void)
{
    if (s_code_len == 0U) {
        return ERR_SUCCESS;
    }
    if (s_code_len > GD32_FLASH_PAGE_SIZE) {
        return ERR_ERROR;
    }
    memset(s_page_buf + s_code_len, 0xFF, GD32_FLASH_PAGE_SIZE - s_code_len);
    if (bl_flash_write_page(s_program_addr, s_page_buf) != ERR_SUCCESS) {
        return ERR_ERROR;
    }
    s_program_addr += GD32_FLASH_PAGE_SIZE;
    s_code_len = 0U;
    return ERR_SUCCESS;
}

uint8_t bl_iap_process(const uint8_t *rx, uint32_t rx_len, uint8_t *tx, uint32_t *tx_len)
{
    *tx_len = 0U;
    if ((rx == NULL) || (rx_len < 1U)) {
        tx[0] = 0x00U;
        tx[1] = 0x01U;
        *tx_len = 2U;
        return ERR_ERROR;
    }

    uint8_t cmd = rx[0];
    uint8_t len = (rx_len >= 2U) ? rx[1] : 0U;
    uint8_t status = ERR_ERROR;

    switch (cmd) {
    case CMD_IAP_INFO:
        memcpy(tx, &g_bl_info, sizeof(g_bl_info));
        *tx_len = (uint32_t)sizeof(g_bl_info);
        return ERR_INFO;

    case CMD_IAP_ERASE:
        bl_iap_reset_state();
        bl_bkp_write_dr2(BKP_UPGRADE_DIRTY);
        status = ERR_SUCCESS;
        break;

    case CMD_IAP_PROM:
        if ((len > 62U) || (rx_len < (uint32_t)(2U + len))) {
            status = ERR_ERROR;
            break;
        }
        memcpy(s_page_buf + s_code_len, rx + 2U, len);
        s_code_len += len;
        if (s_code_len >= GD32_FLASH_PAGE_SIZE) {
            if (bl_flash_write_page(s_program_addr, s_page_buf) != ERR_SUCCESS) {
                status = ERR_ERROR;
                break;
            }
            s_code_len -= GD32_FLASH_PAGE_SIZE;
            if (s_code_len > 0U) {
                memmove(s_page_buf, s_page_buf + GD32_FLASH_PAGE_SIZE, s_code_len);
            }
            s_program_addr += GD32_FLASH_PAGE_SIZE;
        }
        status = ERR_SUCCESS;
        break;

    case CMD_IAP_VERIFY:
        if ((len > 56U) || (rx_len < (uint32_t)(6U + len))) {
            status = ERR_ERROR;
            break;
        }
        if (s_verify_started == 0U) {
            s_verify_started = 1U;
            if (bl_iap_flush_pending_page() != ERR_SUCCESS) {
                status = ERR_ERROR;
                break;
            }
        }
        if ((s_verify_addr < USER_FLASH_BASE) || ((s_verify_addr + len) > USER_FLASH_END)) {
            status = ERR_ERROR;
            break;
        }
        status = ERR_SUCCESS;
        for (uint8_t i = 0U; i < len; i++) {
            if (rx[6U + i] != *(const volatile uint8_t *)(s_verify_addr + i)) {
                status = ERR_ERROR;
                break;
            }
        }
        s_verify_addr += len;
        break;

    case CMD_IAP_END:
        if (bl_iap_flush_pending_page() != ERR_SUCCESS) {
            status = ERR_ERROR;
            break;
        }
        s_verify_started = 0U;
        s_program_addr   = USER_FLASH_BASE;
        s_verify_addr    = USER_FLASH_BASE;
        s_code_len       = 0U;
        g_iap_end_flag   = 1U;
        bl_bkp_write_dr2(BKP_UPGRADE_TRIAL);
        /* ERR_END: no IN packet (matches CH32 Bootloader V2.1.1 & XLinkStudio) */
        *tx_len = 0U;
        return ERR_END;

    case CMD_JUMP_IAP:
        status = ERR_SUCCESS;
        break;

    default:
        status = ERR_ERROR;
        break;
    }

    tx[0] = 0x00U;
    tx[1] = (status == ERR_SUCCESS) ? 0x00U : 0x01U;
    *tx_len = 2U;
    return status;
}
