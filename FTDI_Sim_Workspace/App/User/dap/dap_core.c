#include "dap_core.h"
#include "dap_phy.h"
#include "board_cfg.h"
#include "led_status.h"
#include <string.h>

/* CMSIS-DAP Command IDs */
#define ID_DAP_Info               0x00U
#define ID_DAP_HostStatus         0x01U
#define ID_DAP_Connect            0x02U
#define ID_DAP_Disconnect         0x03U
#define ID_DAP_TransferConfigure  0x04U
#define ID_DAP_Transfer           0x05U
#define ID_DAP_TransferBlock      0x06U
#define ID_DAP_TransferAbort      0x07U
#define ID_DAP_WriteABORT         0x08U
#define ID_DAP_Delay              0x09U
#define ID_DAP_ResetTarget        0x0AU
#define ID_DAP_SWJ_Pins           0x10U
#define ID_DAP_SWJ_Clock          0x11U
#define ID_DAP_SWJ_Sequence       0x12U
#define ID_DAP_SWD_Configure      0x13U
#define ID_DAP_SWD_Sequence       0x1DU
#define ID_DAP_QueueCommands      0x7EU
#define ID_DAP_ExecuteCommands    0x7FU

/* DAP_Info IDs */
#define DAP_ID_VENDOR             0x01U
#define DAP_ID_PRODUCT            0x02U
#define DAP_ID_SER_NUM            0x03U
#define DAP_ID_DAP_FW_VER         0x04U
#define DAP_ID_CAPABILITIES       0xF0U
#define DAP_ID_PACKET_COUNT       0xFEU
#define DAP_ID_PACKET_SIZE        0xFFU

#define DAP_OK                    0x00U
#define DAP_ERROR                 0xFFU

#define DAP_PORT_AUTODETECT       0U
#define DAP_PORT_DISABLED         0U
#define DAP_PORT_SWD              1U

#define DAP_TRANSFER_MISMATCH     (1U << 4)
#define DP_RDBUFF                 0x0CU /* A[3:2]=3 -> RnW=1, APnDP=0 => req=0x0E */

typedef struct {
    uint8_t  debug_port;
    uint16_t packet_size;
    uint8_t  idle_cycles;
    uint16_t retry_count;
    uint16_t match_retry;
    uint32_t match_mask;
    volatile uint8_t transfer_abort;
    char     serial_str[24];
} dap_state_t;

static dap_state_t g_dap;

static inline uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static inline void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

void dap_core_init(void)
{
    memset(&g_dap, 0, sizeof(g_dap));
    g_dap.packet_size = 512U;
    g_dap.retry_count = 100U;
    g_dap.match_retry = 100U;
    g_dap.match_mask  = 0xFFFFFFFFU;
    strncpy(g_dap.serial_str, "XL000000", sizeof(g_dap.serial_str) - 1);
}

void dap_core_reset(void)
{
    dap_phy_deinit();
    g_dap.debug_port = DAP_PORT_DISABLED;
    g_dap.transfer_abort = 0U;
}

void dap_core_set_packet_size(uint16_t packet_size)
{
    if (packet_size >= 64U && packet_size <= DAP_MAX_PACKET_SIZE) {
        g_dap.packet_size = packet_size;
    }
}

void dap_core_set_serial(const char *serial_str)
{
    if (serial_str && serial_str[0]) {
        strncpy(g_dap.serial_str, serial_str, sizeof(g_dap.serial_str) - 1);
        g_dap.serial_str[sizeof(g_dap.serial_str) - 1] = '\0';
    }
}

static uint8_t swd_transfer_retry(uint8_t req, uint32_t *data)
{
    uint32_t retry = g_dap.retry_count;
    uint8_t  ack;
    do {
        ack = dap_phy_swd_transfer(req, data);
    } while ((ack == SWD_ACK_WAIT) && retry-- && !g_dap.transfer_abort);
    return ack;
}

static uint32_t handle_dap_info(uint8_t id, uint8_t *out, uint32_t resp_max)
{
    if (resp_max < 1U) {
        return 0U;
    }

    const char *str = NULL;
    switch (id) {
    case DAP_ID_VENDOR:     str = XLINK_DAP_VENDOR_STR;  break;
    case DAP_ID_PRODUCT:    str = XLINK_DAP_PRODUCT_STR; break;
    case DAP_ID_SER_NUM:    str = g_dap.serial_str;      break;
    case DAP_ID_DAP_FW_VER: str = "2.1.0";               break;
    case DAP_ID_CAPABILITIES:
        if (resp_max < 2U) { out[0] = 0U; return 1U; }
        out[0] = 1U;
        out[1] = 0x01U; /* bit0 = SWD supported */
        return 2U;
    case DAP_ID_PACKET_COUNT:
        if (resp_max < 2U) { out[0] = 0U; return 1U; }
        out[0] = 1U;
        out[1] = 1U;
        return 2U;
    case DAP_ID_PACKET_SIZE:
        if (resp_max < 3U) { out[0] = 0U; return 1U; }
        out[0] = 2U;
        wr_u16(&out[1], g_dap.packet_size);
        return 3U;
    default:
        out[0] = 0U;
        return 1U;
    }

    uint32_t len = (uint32_t)strlen(str) + 1U;
    if (1U + len > resp_max) {
        out[0] = 0U;
        return 1U;
    }
    out[0] = (uint8_t)len;
    memcpy(&out[1], str, len);
    return 1U + len;
}

static uint32_t handle_dap_transfer(const uint8_t *req, uint32_t req_len, uint8_t *resp, uint32_t resp_max, uint32_t *consumed)
{
    if (req_len < 3U || resp_max < 3U) {
        *consumed = req_len;
        return 0U;
    }

    uint8_t  count = req[2];
    uint32_t in_pos = 3U;
    uint32_t out_pos = 3U;
    uint8_t  resp_count = 0U;
    uint8_t  items_consumed = 0U;
    uint8_t  resp_val = SWD_ACK_OK;
    uint8_t  post_read = 0U;
    uint8_t  check_write = 0U;

    g_dap.transfer_abort = 0U;

    for (uint8_t i = 0U; i < count; i++) {
        if (in_pos >= req_len) break;
        uint8_t treq = req[in_pos++];
        items_consumed = (uint8_t)(i + 1U);

        if (treq & DAP_TRANSFER_RnW) {
            if (post_read) {
                if (out_pos + 4U > resp_max) break;
                uint32_t data = 0U;
                if ((treq & (DAP_TRANSFER_APnDP | DAP_TRANSFER_MATCH_VALUE)) == DAP_TRANSFER_APnDP) {
                    resp_val = swd_transfer_retry(treq, &data);
                } else {
                    resp_val = swd_transfer_retry(DP_RDBUFF | DAP_TRANSFER_RnW, &data);
                    post_read = 0U;
                }
                if (resp_val != SWD_ACK_OK) break;
                wr_u32(&resp[out_pos], data);
                out_pos += 4U;
            }

            if (treq & DAP_TRANSFER_MATCH_VALUE) {
                if (in_pos + 4U > req_len) break;
                uint32_t match_val = rd_u32(&req[in_pos]);
                in_pos += 4U;
                uint32_t data = 0U;
                uint32_t retry = g_dap.match_retry;

                if (treq & DAP_TRANSFER_APnDP) {
                    resp_val = swd_transfer_retry(treq, NULL);
                    if (resp_val != SWD_ACK_OK) break;
                }
                do {
                    resp_val = swd_transfer_retry(treq, &data);
                    if (resp_val != SWD_ACK_OK) break;
                } while (((data & g_dap.match_mask) != match_val) && retry-- && !g_dap.transfer_abort);

                if ((data & g_dap.match_mask) != match_val) {
                    resp_val |= DAP_TRANSFER_MISMATCH;
                }
                if (resp_val != SWD_ACK_OK) break;
            } else {
                if (treq & DAP_TRANSFER_APnDP) {
                    if (!post_read) {
                        if (out_pos + 4U > resp_max) break;
                        resp_val = swd_transfer_retry(treq, NULL);
                        if (resp_val != SWD_ACK_OK) break;
                        post_read = 1U;
                    }
                } else {
                    if (out_pos + 4U > resp_max) break;
                    uint32_t data = 0U;
                    resp_val = swd_transfer_retry(treq, &data);
                    if (resp_val != SWD_ACK_OK) break;
                    wr_u32(&resp[out_pos], data);
                    out_pos += 4U;
                }
            }
            check_write = 0U;
        } else {
            if (post_read) {
                if (out_pos + 4U > resp_max) break;
                uint32_t data = 0U;
                resp_val = swd_transfer_retry(DP_RDBUFF | DAP_TRANSFER_RnW, &data);
                post_read = 0U;
                if (resp_val != SWD_ACK_OK) break;
                wr_u32(&resp[out_pos], data);
                out_pos += 4U;
            }
            if (in_pos + 4U > req_len) break;
            uint32_t data = rd_u32(&req[in_pos]);
            in_pos += 4U;

            if (treq & DAP_TRANSFER_MATCH_MASK) {
                g_dap.match_mask = data;
                resp_val = SWD_ACK_OK;
            } else {
                resp_val = swd_transfer_retry(treq, &data);
                if (resp_val != SWD_ACK_OK) break;
                check_write = 1U;
            }
        }

        resp_count++;
        if (g_dap.transfer_abort) break;
    }

    if (resp_val == SWD_ACK_OK) {
        if (post_read) {
            if (out_pos + 4U <= resp_max) {
                uint32_t data = 0U;
                resp_val = swd_transfer_retry(DP_RDBUFF | DAP_TRANSFER_RnW, &data);
                if (resp_val == SWD_ACK_OK) {
                    wr_u32(&resp[out_pos], data);
                    out_pos += 4U;
                }
            }
        } else if (check_write) {
            resp_val = swd_transfer_retry(DP_RDBUFF | DAP_TRANSFER_RnW, NULL);
        }
    }

    /* Skip any unconsumed input items of this command if we broke early */
    for (uint8_t i = items_consumed; i < count && in_pos < req_len; i++) {
        uint8_t treq = req[in_pos++];
        if (!(treq & DAP_TRANSFER_RnW) || (treq & DAP_TRANSFER_MATCH_VALUE)) {
            in_pos += 4U;
        }
    }

    resp[0] = ID_DAP_Transfer;
    resp[1] = resp_count;
    resp[2] = resp_val;
    *consumed = (in_pos <= req_len) ? in_pos : req_len;
    return out_pos;
}

static uint32_t handle_dap_transfer_block(const uint8_t *req, uint32_t req_len, uint8_t *resp, uint32_t resp_max, uint32_t *consumed)
{
    if (req_len < 5U || resp_max < 4U) {
        *consumed = req_len;
        return 0U;
    }

    uint16_t count = rd_u16(&req[2]);
    uint8_t  treq  = req[4];
    uint32_t in_pos = 5U;
    uint32_t out_pos = 4U;
    uint16_t resp_count = 0U;
    uint8_t  resp_val = SWD_ACK_OK;

    g_dap.transfer_abort = 0U;

    if (count > 0U) {
        if (treq & DAP_TRANSFER_RnW) {
            uint16_t max_words = (uint16_t)((resp_max - 4U) / 4U);
            uint16_t rd_count = (count <= max_words) ? count : max_words;
            if (rd_count > 0U) {
                if (treq & DAP_TRANSFER_APnDP) {
                    resp_val = swd_transfer_retry(treq, NULL);
                    if (resp_val == SWD_ACK_OK) {
                        for (uint16_t i = 0U; i < rd_count; i++) {
                            uint32_t data = 0U;
                            uint8_t r = (i + 1U == rd_count) ? (DP_RDBUFF | DAP_TRANSFER_RnW) : treq;
                            resp_val = swd_transfer_retry(r, &data);
                            if (resp_val != SWD_ACK_OK) break;
                            wr_u32(&resp[out_pos], data);
                            out_pos += 4U;
                            resp_count++;
                            if (g_dap.transfer_abort) break;
                        }
                    }
                } else {
                    for (uint16_t i = 0U; i < rd_count; i++) {
                        uint32_t data = 0U;
                        resp_val = swd_transfer_retry(treq, &data);
                        if (resp_val != SWD_ACK_OK) break;
                        wr_u32(&resp[out_pos], data);
                        out_pos += 4U;
                        resp_count++;
                        if (g_dap.transfer_abort) break;
                    }
                }
            }
        } else {
            for (uint16_t i = 0U; i < count; i++) {
                if (in_pos + 4U > req_len) break;
                uint32_t data = rd_u32(&req[in_pos]);
                in_pos += 4U;
                resp_val = swd_transfer_retry(treq, &data);
                if (resp_val != SWD_ACK_OK) break;
                resp_count++;
                if (g_dap.transfer_abort) break;
            }
            if (resp_val == SWD_ACK_OK) {
                resp_val = swd_transfer_retry(DP_RDBUFF | DAP_TRANSFER_RnW, NULL);
            }
            in_pos = 5U + (uint32_t)count * 4U;
        }
    }

    resp[0] = ID_DAP_TransferBlock;
    wr_u16(&resp[1], resp_count);
    resp[3] = resp_val;
    *consumed = (in_pos <= req_len) ? in_pos : req_len;
    return out_pos;
}

static uint32_t execute_one(const uint8_t *req, uint32_t req_len, uint8_t *resp, uint32_t resp_max, uint32_t *consumed)
{
    if (req_len == 0U || resp_max < 2U) {
        *consumed = req_len;
        return 0U;
    }

    uint8_t cmd = req[0];
    resp[0] = cmd;

    switch (cmd) {
    case ID_DAP_Info:
        *consumed = 2U;
        return 1U + handle_dap_info((req_len >= 2U) ? req[1] : 0U, &resp[1], resp_max - 1U);

    case ID_DAP_HostStatus:
        if (req_len >= 3U && req[1] == 0U && req[2] != 0U) {
            led_notify_activity();
        }
        resp[1] = DAP_OK;
        *consumed = 3U;
        return 2U;

    case ID_DAP_Connect: {
        uint8_t port = (req_len >= 2U) ? req[1] : DAP_PORT_AUTODETECT;
        if (port == DAP_PORT_AUTODETECT || port == DAP_PORT_SWD) {
            dap_phy_init();
            g_dap.debug_port = DAP_PORT_SWD;
            resp[1] = DAP_PORT_SWD;
        } else {
            resp[1] = DAP_PORT_DISABLED;
        }
        *consumed = 2U;
        return 2U;
    }

    case ID_DAP_Disconnect:
        dap_phy_deinit();
        g_dap.debug_port = DAP_PORT_DISABLED;
        resp[1] = DAP_OK;
        *consumed = 1U;
        return 2U;

    case ID_DAP_TransferConfigure:
        if (req_len >= 6U) {
            g_dap.idle_cycles = req[1];
            g_dap.retry_count = rd_u16(&req[2]);
            g_dap.match_retry = rd_u16(&req[4]);
            dap_phy_set_idle_cycles(g_dap.idle_cycles);
            resp[1] = DAP_OK;
        } else {
            resp[1] = DAP_ERROR;
        }
        *consumed = 6U;
        return 2U;

    case ID_DAP_Transfer:
        led_notify_activity();
        return handle_dap_transfer(req, req_len, resp, resp_max, consumed);

    case ID_DAP_TransferBlock:
        led_notify_activity();
        return handle_dap_transfer_block(req, req_len, resp, resp_max, consumed);

    case ID_DAP_TransferAbort:
        g_dap.transfer_abort = 1U;
        *consumed = 1U;
        return 0U;

    case ID_DAP_WriteABORT:
        if (req_len >= 6U) {
            uint32_t data = rd_u32(&req[2]);
            uint8_t ack = dap_phy_swd_transfer(0x00U, &data); /* DP Write addr 0x00 (ABORT) */
            resp[1] = (ack == SWD_ACK_OK) ? DAP_OK : DAP_ERROR;
        } else {
            resp[1] = DAP_ERROR;
        }
        *consumed = 6U;
        return 2U;

    case ID_DAP_Delay:
        if (req_len >= 3U) {
            dap_phy_delay_us(rd_u16(&req[1]));
            resp[1] = DAP_OK;
        } else {
            resp[1] = DAP_ERROR;
        }
        *consumed = 3U;
        return 2U;

    case ID_DAP_ResetTarget:
        *consumed = 1U;
        if (resp_max < 3U) {
            return 0U;
        }
        resp[1] = DAP_OK;
        resp[2] = 0U; /* No device-specific reset sequence */
        return 3U;

    case ID_DAP_SWJ_Pins:
        if (req_len >= 7U) {
            uint8_t pin_out = req[1];
            uint8_t pin_sel = req[2];
            uint32_t wait_us = rd_u32(&req[3]);
            resp[1] = dap_phy_swj_pins(pin_out, pin_sel, wait_us);
        } else {
            resp[1] = 0U;
        }
        *consumed = 7U;
        return 2U;

    case ID_DAP_SWJ_Clock:
        if (req_len >= 5U) {
            uint32_t hz = rd_u32(&req[1]);
            if (hz > 0U) {
                dap_phy_set_clock(hz);
                resp[1] = DAP_OK;
            } else {
                resp[1] = DAP_ERROR;
            }
        } else {
            resp[1] = DAP_ERROR;
        }
        *consumed = 5U;
        return 2U;

    case ID_DAP_SWJ_Sequence:
        if (req_len >= 2U) {
            uint32_t bits = (req[1] == 0U) ? 256U : req[1];
            uint32_t bytes = (bits + 7U) >> 3;
            if (2U + bytes <= req_len) {
                dap_phy_swj_sequence(bits, &req[2]);
                resp[1] = DAP_OK;
            } else {
                resp[1] = DAP_ERROR;
            }
            *consumed = 2U + bytes;
        } else {
            resp[1] = DAP_ERROR;
            *consumed = req_len;
        }
        return 2U;

    case ID_DAP_SWD_Configure:
        if (req_len >= 2U) {
            uint8_t cfg = req[1];
            dap_phy_swd_configure((uint8_t)((cfg & 0x03U) + 1U), (uint8_t)((cfg >> 2) & 0x01U));
            resp[1] = DAP_OK;
        } else {
            resp[1] = DAP_ERROR;
        }
        *consumed = 2U;
        return 2U;

    case ID_DAP_SWD_Sequence: {
        if (req_len < 2U) {
            resp[1] = DAP_ERROR;
            *consumed = req_len;
            return 2U;
        }
        uint8_t seq_cnt = req[1];
        uint32_t in_pos = 2U;
        uint32_t out_pos = 2U;
        resp[1] = DAP_OK;
        for (uint8_t s = 0U; s < seq_cnt && in_pos < req_len; s++) {
            uint8_t info = req[in_pos++];
            uint32_t bits = info & 0x3FU;
            if (bits == 0U) bits = 64U;
            uint32_t bytes = (bits + 7U) >> 3;
            if (info & 0x80U) {
                if (out_pos + bytes <= resp_max) {
                    dap_phy_swd_sequence_in(bits, &resp[out_pos]);
                    out_pos += bytes;
                }
            } else {
                if (in_pos + bytes <= req_len) {
                    dap_phy_swd_sequence_out(bits, &req[in_pos]);
                }
                in_pos += bytes;
            }
        }
        *consumed = (in_pos <= req_len) ? in_pos : req_len;
        return out_pos;
    }

    default:
        resp[0] = 0xFFU; /* DAP_INVALID */
        *consumed = req_len;
        return 1U;
    }
}

uint32_t dap_core_execute(const uint8_t *req, uint32_t req_len, uint8_t *resp, uint32_t resp_max)
{
    if (req_len == 0U || resp_max < 2U) return 0U;

    if (req[0] == ID_DAP_ExecuteCommands || req[0] == ID_DAP_QueueCommands) {
        if (req_len < 2U) return 0U;
        uint8_t num = req[1];
        uint32_t in_pos = 2U;
        uint32_t out_pos = 2U;
        uint8_t executed = 0U;
        resp[0] = req[0];
        for (uint8_t i = 0U; i < num && in_pos < req_len && out_pos < resp_max; i++) {
            uint32_t c = 0U;
            uint32_t rem_out = resp_max - out_pos;
            uint32_t r = execute_one(&req[in_pos], req_len - in_pos, &resp[out_pos], rem_out, &c);
            in_pos += (c > 0U) ? c : (req_len - in_pos);
            if (r > rem_out) r = rem_out;
            out_pos += r;
            executed++;
        }
        resp[1] = executed;
        return out_pos;
    }

    uint32_t consumed = 0U;
    return execute_one(req, req_len, resp, resp_max, &consumed);
}
