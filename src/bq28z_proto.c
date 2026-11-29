#include "bq28z/bq28z_proto.h"
#include "internal/bq28z_internal.h"
#include <string.h>

BQ28Z_STATIC_ASSERT(BQ28Z_PROTO_MAX_PAYLOAD >= 64u, proto_max_payload_min);
#if BQ28Z_ENABLE_EXT_STATUS
BQ28Z_STATIC_ASSERT(BQ28Z_PROTO_MAX_PAYLOAD >= 129u, proto_ext_status_payload_min);
#endif
#if BQ28Z_ENABLE_ROM_DUMP
BQ28Z_STATIC_ASSERT(BQ28Z_PROTO_MAX_PAYLOAD >= 39u, proto_rom_dump_payload_min);
#endif

static void wr_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void wr_i16_le(uint8_t *p, int16_t v) {
    wr_u16_le(p, (uint16_t)v);
}

static void wr_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static uint16_t rd_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t rd_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

#if BQ28Z_USE_HW_CRC && defined(STM32G0B1xx)
#include "stm32g0xx_hal.h"
uint16_t bq28z_proto_crc16(const uint8_t *data, size_t len) {
    uint32_t primask;
    uint16_t res;
    if (!data && len > 0u) { return 0xFFFFu; }
    primask = __get_PRIMASK();
    __disable_irq();
    __HAL_RCC_CRC_CLK_ENABLE();
    /* RM0444 s14.3.2: set 16-bit polysize first, then POL/INIT, then trigger RESET */
    CRC->CR   = CRC_CR_POLYSIZE_0;
    CRC->POL  = 0x1021u;
    CRC->INIT = 0xFFFFu;
    CRC->CR  |= CRC_CR_RESET;
    for (size_t i = 0u; i < len; ++i) {
        *((volatile uint8_t *)&CRC->DR) = data[i];
    }
    res = (uint16_t)(CRC->DR & 0xFFFFu);
    if (primask == 0u) {
        __enable_irq();
    }
    return res;
}
#else
/* Nibble-table CRC16-CCITT (32 B .rodata instead of 512 B full table) */
static const uint16_t k_crc16_nibble[16] = {
    0x0000u, 0x1021u, 0x2042u, 0x3063u, 0x4084u, 0x50A5u, 0x60C6u, 0x70E7u,
    0x8108u, 0x9129u, 0xA14Au, 0xB16Bu, 0xC18Cu, 0xD1ADu, 0xE1CEu, 0xF1EFu
};

uint16_t bq28z_proto_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFFu;
    if (!data && len > 0u) { return crc; }
    for (size_t i = 0u; i < len; ++i) {
        crc = (uint16_t)((crc << 4u) ^ k_crc16_nibble[((crc >> 12u) ^ (data[i] >> 4u)) & 0x0Fu]);
        crc = (uint16_t)((crc << 4u) ^ k_crc16_nibble[((crc >> 12u) ^ (data[i] & 0x0Fu)) & 0x0Fu]);
    }
    return crc;
}
#endif

void bq28z_proto_session_init(bq28z_proto_session_t *sess,
                              uint8_t *shared_arena, size_t arena_cap) {
    if (!sess) { return; }
    memset(sess, 0, sizeof(*sess));
    sess->shared_arena = shared_arena;
    sess->arena_cap = arena_cap;
}

void bq28z_proto_session_release(bq28z_proto_session_t *sess) {
    if (!sess) { return; }
    if (sess->shared_arena && sess->arena_claimed > 0u) {
        bq28z_secure_zero(sess->shared_arena, sess->arena_claimed);
    }
    sess->active = false;
    sess->negotiated_caps = 0u;
    sess->negotiated_max_payload = 0u;
    sess->arena_claimed = 0u;
}

void bq28z_proto_parser_init(bq28z_proto_parser_t *p) {
    if (!p) { return; }
    memset(p, 0, sizeof(*p));
}

bool bq28z_proto_parser_feed(bq28z_proto_parser_t *p, uint8_t byte,
                             bq28z_proto_frame_t *out_frame) {
    if (!p || !out_frame) { return false; }

    switch (p->state) {
        case 0u:
            if (byte == BQ28Z_PROTO_SOF0) {
                p->raw[0] = byte;
                p->state = 1u;
            }
            return false;
        case 1u:
            if (byte == BQ28Z_PROTO_SOF1) {
                p->raw[1] = byte;
                p->idx = 2u;
                p->state = 2u;
            } else if (byte != BQ28Z_PROTO_SOF0) {
                p->state = 0u;
            }
            return false;
        case 2u:
            p->raw[p->idx++] = byte;
            if (p->idx == BQ28Z_PROTO_HDR_LEN) {
                uint16_t plen = rd_u16_le(&p->raw[5]);
                if (p->raw[2] != BQ28Z_PROTO_VER || plen > BQ28Z_PROTO_MAX_PAYLOAD) {
                    p->state = 0u;
                    return false;
                }
                p->expected_len = (uint16_t)(BQ28Z_PROTO_HDR_LEN + plen + BQ28Z_PROTO_CRC_LEN);
                p->state = 3u;
            }
            return false;
        case 3u:
            p->raw[p->idx++] = byte;
            if (p->idx >= p->expected_len) {
                uint16_t plen = rd_u16_le(&p->raw[5]);
                uint16_t got_crc = rd_u16_le(&p->raw[BQ28Z_PROTO_HDR_LEN + plen]);
                uint16_t calc_crc = bq28z_proto_crc16(&p->raw[2], 5u + plen);
                p->state = 0u;
                if (got_crc != calc_crc) {
                    if (p->raw[3] == (uint8_t)BQ28Z_CMD_UNLOCK) {
                        bq28z_secure_zero(p->raw, sizeof(p->raw));
                    }
                    return false;
                }
                out_frame->ver = p->raw[2];
                out_frame->cmd = p->raw[3];
                out_frame->seq = p->raw[4];
                out_frame->len = plen;
                if (plen > 0u) {
                    memcpy(out_frame->payload, &p->raw[BQ28Z_PROTO_HDR_LEN], plen);
                }
                if (out_frame->cmd == (uint8_t)BQ28Z_CMD_UNLOCK) {
                    bq28z_secure_zero(p->raw, sizeof(p->raw));
                }
                return true;
            }
            return false;
        default:
            p->state = 0u;
            return false;
    }
}

size_t bq28z_proto_encode(uint8_t cmd, uint8_t seq,
                          const uint8_t *payload, uint16_t payload_len,
                          uint8_t *out_buf, size_t out_cap) {
    size_t total = (size_t)BQ28Z_PROTO_HDR_LEN + payload_len + BQ28Z_PROTO_CRC_LEN;
    uint16_t crc;
    if (!out_buf || (!payload && payload_len > 0u) ||
        payload_len > BQ28Z_PROTO_MAX_PAYLOAD || out_cap < total) {
        return 0u;
    }
    out_buf[0] = BQ28Z_PROTO_SOF0;
    out_buf[1] = BQ28Z_PROTO_SOF1;
    out_buf[2] = BQ28Z_PROTO_VER;
    out_buf[3] = cmd;
    out_buf[4] = seq;
    wr_u16_le(&out_buf[5], payload_len);
    if (payload_len > 0u) {
        memmove(&out_buf[BQ28Z_PROTO_HDR_LEN], payload, payload_len);
    }
    crc = bq28z_proto_crc16(&out_buf[2], 5u + payload_len);
    wr_u16_le(&out_buf[BQ28Z_PROTO_HDR_LEN + payload_len], crc);
    return total;
}

#if BQ28Z_ENABLE_ROM_DUMP
typedef struct {
    uint8_t *dst;
    size_t   cap;
    size_t   written;
} dump_collect_ctx_t;

static bq28z_status_t dump_collect_cb(bq28z_rom_region_t region, uint32_t addr,
                                      const uint8_t *data, size_t len, void *u) {
    dump_collect_ctx_t *c = (dump_collect_ctx_t *)u;
    (void)region;
    (void)addr;
    if (len > c->cap - c->written) {
        return BQ28Z_ERR_OUT_OF_RANGE;
    }
    memcpy(&c->dst[c->written], data, len);
    c->written += len;
    return BQ28Z_OK;
}
#endif

static uint16_t required_arena_for_caps(uint32_t caps) {
    if (caps & (BQ28Z_CAP_ROM_DUMP | BQ28Z_CAP_ROM_FLASH)) {
        return 320u;
    }
    if (caps & (BQ28Z_CAP_EXT_STATUS | BQ28Z_CAP_DF_READ | BQ28Z_CAP_DF_WRITE)) {
        return 160u;
    }
    return 64u;
}

static uint32_t required_cap_for_cmd(uint8_t cmd) {
    switch ((bq28z_proto_cmd_t)cmd) {
        case BQ28Z_CMD_GET_INFO:        return BQ28Z_CAP_INFO;
        case BQ28Z_CMD_GET_EXT_STATUS:  return BQ28Z_CAP_EXT_STATUS;
        case BQ28Z_CMD_UNLOCK:
        case BQ28Z_CMD_SEAL:
        case BQ28Z_CMD_RESET:           return BQ28Z_CAP_SECURITY;
        case BQ28Z_CMD_READ_DF:         return BQ28Z_CAP_DF_READ;
        case BQ28Z_CMD_WRITE_DF:
        case BQ28Z_CMD_SET_PARAM:       return BQ28Z_CAP_DF_WRITE;
        case BQ28Z_CMD_ROM_DUMP:        return BQ28Z_CAP_ROM_DUMP;
        case BQ28Z_CMD_ROM_FLASH_BEGIN:
        case BQ28Z_CMD_ROM_FLASH_DATA:
        case BQ28Z_CMD_ROM_FLASH_END:
        case BQ28Z_CMD_ROM_ABORT:       return BQ28Z_CAP_ROM_FLASH;
        default:                        return 0u;
    }
}

size_t bq28z_proto_dispatch_session(bq28z_ctx_t *ctx, bq28z_proto_session_t *sess,
                                    const bq28z_proto_frame_t *req,
                                    uint8_t *resp_buf, size_t resp_cap) {
    uint8_t *pay;
    uint16_t pay_len = 2u;
    uint16_t max_pay = (uint16_t)BQ28Z_PROTO_MAX_PAYLOAD;
    bq28z_status_t st = BQ28Z_ERR_UNSUPPORTED;
    uint8_t resp_cmd;

    if (!bq28z_ctx_is_valid(ctx) || !req || !resp_buf ||
        resp_cap < (size_t)BQ28Z_PROTO_HDR_LEN + 2u + BQ28Z_PROTO_CRC_LEN) {
        return 0u;
    }
    /* Encode response payload in-place inside resp_buf to save 320 B Cortex-M0+ stack */
    pay = &resp_buf[BQ28Z_PROTO_HDR_LEN];
    if (resp_cap < (size_t)BQ28Z_PROTO_HDR_LEN + max_pay + BQ28Z_PROTO_CRC_LEN) {
        max_pay = (uint16_t)(resp_cap - BQ28Z_PROTO_HDR_LEN - BQ28Z_PROTO_CRC_LEN);
    }
    resp_cmd = (uint8_t)(req->cmd | BQ28Z_PROTO_RESP_MASK);

    if (req->len > BQ28Z_PROTO_MAX_PAYLOAD) {
        wr_i16_le(&pay[0], (int16_t)BQ28Z_ERR_OUT_OF_RANGE);
        return bq28z_proto_encode(resp_cmd, req->seq, pay, 2u, resp_buf, resp_cap);
    }

    /* If a session object is bound, enforce handshake, negotiated caps, and max payload */
    if (sess &&
        req->cmd != (uint8_t)BQ28Z_CMD_PING &&
        req->cmd != (uint8_t)BQ28Z_CMD_HANDSHAKE &&
        req->cmd != (uint8_t)BQ28Z_CMD_DISCONNECT) {
        uint32_t need_cap;
        if (!sess->active) {
            wr_i16_le(&pay[0], (int16_t)BQ28Z_ERR_NO_SESSION);
            return bq28z_proto_encode(resp_cmd, req->seq, pay, 2u, resp_buf, resp_cap);
        }
        need_cap = required_cap_for_cmd(req->cmd);
        if (need_cap != 0u && (sess->negotiated_caps & need_cap) == 0u) {
            wr_i16_le(&pay[0], (int16_t)BQ28Z_ERR_UNSUPPORTED);
            return bq28z_proto_encode(resp_cmd, req->seq, pay, 2u, resp_buf, resp_cap);
        }
        if (sess->negotiated_max_payload > 0u && sess->negotiated_max_payload < max_pay) {
            max_pay = sess->negotiated_max_payload;
        }
        if (req->len > max_pay) {
            wr_i16_le(&pay[0], (int16_t)BQ28Z_ERR_OUT_OF_RANGE);
            return bq28z_proto_encode(resp_cmd, req->seq, pay, 2u, resp_buf, resp_cap);
        }
    }

    switch ((bq28z_proto_cmd_t)req->cmd) {
        case BQ28Z_CMD_PING:
            if (max_pay < 7u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
            st = BQ28Z_OK;
            pay[2] = BQ28Z_PROTO_VER;
            wr_u16_le(&pay[3], ctx->profile->device_type);
            wr_u16_le(&pay[5], ctx->profile->fw_version);
            pay_len = 7u;
            break;

        case BQ28Z_CMD_HANDSHAKE: {
            if (max_pay < 14u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
            uint32_t compiled = bq28z_get_compiled_caps();
            uint32_t wanted = (req->len >= 4u) ? rd_u32_le(&req->payload[0]) : compiled;
            uint16_t wanted_pay = (req->len >= 6u) ? rd_u16_le(&req->payload[4])
                                                   : (uint16_t)BQ28Z_PROTO_MAX_PAYLOAD;
            uint32_t active = compiled & wanted;
            if (wanted_pay > 0u && wanted_pay < 14u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
            if (sess && sess->shared_arena && sess->arena_cap < 14u) {
                st = BQ28Z_ERR_OUT_OF_RANGE;
                break;
            }
            uint16_t need = required_arena_for_caps(active);
            if (wanted_pay > 0u && wanted_pay < need) { need = wanted_pay; }
            if (need > BQ28Z_PROTO_MAX_PAYLOAD) { need = BQ28Z_PROTO_MAX_PAYLOAD; }
            if (sess) {
                if (sess->shared_arena && need > sess->arena_cap) {
                    need = (uint16_t)sess->arena_cap;
                }
                if (need < 14u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
                sess->active = true;
                sess->negotiated_caps = active;
                sess->negotiated_max_payload = need;
                sess->arena_claimed = sess->shared_arena ? (size_t)need : 0u;
            }
            st = BQ28Z_OK;
            wr_u32_le(&pay[2], compiled);
            wr_u32_le(&pay[6], active);
            wr_u16_le(&pay[10], need);
            wr_u16_le(&pay[12], sess ? (uint16_t)sess->arena_claimed : 0u);
            pay_len = 14u;
            break;
        }

        case BQ28Z_CMD_DISCONNECT:
            if (sess) { bq28z_proto_session_release(sess); }
            st = BQ28Z_OK;
            break;

#if BQ28Z_ENABLE_INFO
        case BQ28Z_CMD_GET_INFO: {
            if (max_pay < 48u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
            bq28z_std_info_t info;
            st = bq28z_info_read_std(ctx, &info);
            if (st == BQ28Z_OK) {
                uint8_t *p = &pay[2];
                wr_i16_le(&p[0],  info.at_rate_ma);
                wr_u16_le(&p[2],  info.at_rate_tte_min);
                wr_u16_le(&p[4],  info.temp_01k);
                wr_u16_le(&p[6],  info.voltage_mv);
                wr_u16_le(&p[8],  info.battery_status);
                wr_i16_le(&p[10], info.current_ma);
                wr_u16_le(&p[12], info.remaining_cap_mah);
                wr_u16_le(&p[14], info.full_charge_cap_mah);
                wr_u16_le(&p[16], info.charging_current_ma);
                wr_u16_le(&p[18], info.charging_voltage_mv);
                wr_u16_le(&p[20], info.avg_tte_min);
                wr_u16_le(&p[22], info.avg_ttf_min);
                wr_i16_le(&p[24], info.standby_current_ma);
                wr_u16_le(&p[26], info.standby_tte_min);
                wr_i16_le(&p[28], info.max_load_current_ma);
                wr_u16_le(&p[30], info.max_load_tte_min);
                wr_i16_le(&p[32], info.avg_power_10mw);
                wr_u16_le(&p[34], info.btp_discharge_set_mah);
                wr_u16_le(&p[36], info.btp_charge_set_mah);
                wr_u16_le(&p[38], info.cycle_count);
                wr_u16_le(&p[40], info.rsoc_pct);
                wr_u16_le(&p[42], info.soh_pct);
                wr_u16_le(&p[44], info.design_cap_mah);
                pay_len = 48u;
            }
            break;
        }
#endif

#if BQ28Z_ENABLE_EXT_STATUS
        case BQ28Z_CMD_GET_EXT_STATUS: {
            if (max_pay < 129u) { st = BQ28Z_ERR_OUT_OF_RANGE; break; }
            bq28z_ext_status_t ext;
            st = bq28z_info_read_ext_status(ctx, &ext);
            if (st == BQ28Z_OK) {
                uint8_t *p = &pay[2];
                size_t o = 0u;
                wr_u16_le(&p[o], ext.id.device_type);  o += 2u;
                wr_u16_le(&p[o], ext.id.fw_version);   o += 2u;
                wr_u16_le(&p[o], ext.id.fw_build);     o += 2u;
                wr_u16_le(&p[o], ext.id.hw_version);   o += 2u;
                wr_u16_le(&p[o], ext.id.chem_id);      o += 2u;
                wr_u32_le(&p[o], ext.safety_alert);    o += 4u;
                wr_u32_le(&p[o], ext.safety_status);   o += 4u;
                wr_u32_le(&p[o], ext.pf_alert);        o += 4u;
                wr_u32_le(&p[o], ext.pf_status);       o += 4u;
                wr_u32_le(&p[o], ext.operation_status);o += 4u;
                wr_u32_le(&p[o], ext.charging_status); o += 4u;
                wr_u32_le(&p[o], ext.gauging_status);  o += 4u;
                wr_u16_le(&p[o], ext.manufacturing_status); o += 2u;
                p[o++] = (uint8_t)ext.sec_state;
                wr_u16_le(&p[o], ext.da1.cell1_mv);    o += 2u;
                wr_u16_le(&p[o], ext.da1.cell2_mv);    o += 2u;
                wr_u16_le(&p[o], ext.da1.bat_mv);      o += 2u;
                wr_u16_le(&p[o], ext.da1.pack_mv);     o += 2u;
                wr_i16_le(&p[o], ext.da1.cell1_ma);    o += 2u;
                wr_i16_le(&p[o], ext.da1.cell2_ma);    o += 2u;
                wr_i16_le(&p[o], ext.da1.power_10mw);  o += 2u;
                wr_i16_le(&p[o], ext.da1.avg_power_10mw); o += 2u;
                wr_u16_le(&p[o], ext.da2.int_temp_01k);   o += 2u;
                wr_u16_le(&p[o], ext.da2.ts1_temp_01k);   o += 2u;
                wr_u16_le(&p[o], ext.da2.cell_temp_01k);  o += 2u;
                wr_u16_le(&p[o], ext.da2.fet_temp_01k);   o += 2u;
                wr_u16_le(&p[o], ext.it.qmax_cell1_mah);  o += 2u;
                wr_u16_le(&p[o], ext.it.qmax_cell2_mah);  o += 2u;
                wr_u16_le(&p[o], ext.it.dod0_cell1);      o += 2u;
                wr_u16_le(&p[o], ext.it.dod0_cell2);      o += 2u;
                wr_u32_le(&p[o], ext.it.state_time_s);    o += 4u;
                wr_u16_le(&p[o], ext.strings.serial_number); o += 2u;
                memcpy(&p[o], ext.strings.manufacturer_name, BQ28Z_STRING_MAX);
                o += BQ28Z_STRING_MAX;
                memcpy(&p[o], ext.strings.device_name, BQ28Z_STRING_MAX);
                o += BQ28Z_STRING_MAX;
                pay_len = (uint16_t)(2u + o);
            }
            break;
        }
#endif

#if BQ28Z_ENABLE_SECURITY
        case BQ28Z_CMD_UNLOCK:
            if (req->len < 9u || req->payload[8] < 1u || req->payload[8] > 3u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint32_t uk = rd_u32_le(&req->payload[0]);
                uint32_t fk = rd_u32_le(&req->payload[4]);
                uint8_t mode = req->payload[8];
                bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
                if (mode == 1u) { st = bq28z_sec_unseal(ctx, uk); }
                else if (mode == 2u) { st = bq28z_sec_full_access(ctx, fk); }
                else { st = bq28z_sec_unlock_full(ctx, uk, fk); }
                bq28z_secure_zero(&uk, sizeof(uk));
                bq28z_secure_zero(&fk, sizeof(fk));
#if BQ28Z_ENABLE_INFO
                (void)bq28z_info_read_op_status(ctx, NULL, &sec);
#endif
                if (max_pay >= 3u) {
                    pay[2] = (uint8_t)sec;
                    pay_len = 3u;
                }
            }
            break;

        case BQ28Z_CMD_SEAL:
            st = bq28z_sec_seal(ctx);
            break;

        case BQ28Z_CMD_RESET:
            st = bq28z_sec_reset(ctx);
            break;
#endif

#if BQ28Z_ENABLE_DF_READ
        case BQ28Z_CMD_READ_DF:
            if (req->len < 4u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint16_t addr = rd_u16_le(&req->payload[0]);
                uint16_t len = rd_u16_le(&req->payload[2]);
                uint16_t lim = (max_pay > 2u) ? (uint16_t)(max_pay - 2u) : 0u;
                if (len == 0u || len > lim) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    st = bq28z_df_read(ctx, addr, &pay[2], len);
                    if (st == BQ28Z_OK) { pay_len = (uint16_t)(2u + len); }
                }
            }
            break;
#endif

#if BQ28Z_ENABLE_DF_WRITE
        case BQ28Z_CMD_WRITE_DF:
            if (req->len < 3u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint16_t addr = rd_u16_le(&req->payload[0]);
                st = bq28z_df_write(ctx, addr, &req->payload[2], (size_t)(req->len - 2u));
            }
            break;

        case BQ28Z_CMD_SET_PARAM:
            if (req->len < 5u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_df_param_id_t pid = (bq28z_df_param_id_t)req->payload[0];
                int32_t val = (int32_t)rd_u32_le(&req->payload[1]);
                st = bq28z_df_set_param(ctx, pid, val);
            }
            break;
#endif

#if BQ28Z_ENABLE_ROM_DUMP
        case BQ28Z_CMD_ROM_DUMP:
            if (req->len < 7u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_rom_region_t reg = (bq28z_rom_region_t)req->payload[0];
                uint32_t off = rd_u32_le(&req->payload[1]);
                uint16_t len = rd_u16_le(&req->payload[5]);
                uint16_t max_dump = (max_pay > 7u) ? (uint16_t)(max_pay - 7u) : 0u;
                const bq28z_rom_region_desc_t *rd = bq28z_profile_get_rom_region(ctx->profile, reg);
                if (max_dump > 256u) { max_dump = 256u; }
                if (!rd || len == 0u || len > max_dump) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    dump_collect_ctx_t dc = { &pay[7], (size_t)max_dump, 0u };
                    st = bq28z_rom_dump(ctx, reg, off, len, dump_collect_cb, &dc);
                    if (st == BQ28Z_OK) {
                        pay[2] = (uint8_t)reg;
                        wr_u32_le(&pay[3], rd->start_addr + off);
                        pay_len = (uint16_t)(7u + dc.written);
                    }
                }
            }
            break;
#endif

#if BQ28Z_ENABLE_ROM_FLASH
        case BQ28Z_CMD_ROM_FLASH_BEGIN:
            if (req->len < 1u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bool erase_df = (req->payload[0] & 0x01u) != 0u;
                bool erase_if = (req->payload[0] & 0x02u) != 0u;
                st = bq28z_rom_flash_begin(ctx, erase_df, erase_if);
            }
            break;

        case BQ28Z_CMD_ROM_FLASH_DATA:
            if (req->len < 6u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_rom_region_t reg = (bq28z_rom_region_t)req->payload[0];
                uint32_t addr = rd_u32_le(&req->payload[1]);
                st = bq28z_rom_flash_write(ctx, reg, addr, &req->payload[5],
                                           (size_t)(req->len - 5u));
            }
            break;

        case BQ28Z_CMD_ROM_FLASH_END:
            if (req->len < 1u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                st = bq28z_rom_flash_end(ctx, req->payload[0] != 0u);
            }
            break;

        case BQ28Z_CMD_ROM_ABORT:
            st = bq28z_rom_abort(ctx);
            break;
#endif

        case BQ28Z_CMD_SELECT_SLOT:
            if (req->len > 1u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else if (req->len == 1u && req->payload[0] != 0u) {
                st = BQ28Z_ERR_OUT_OF_RANGE;
            } else if (max_pay < 4u) {
                st = BQ28Z_ERR_OUT_OF_RANGE;
            } else {
                st = BQ28Z_OK;
            }
            if (max_pay >= 4u) {
                pay[2] = 0u; /* active_slot */
                pay[3] = 1u; /* slot_count (single-slot standalone dispatch) */
                pay_len = 4u;
            }
            break;

        case BQ28Z_CMD_BUS_RECOVER: {
            bool in_rom = false;
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
            bool attempt_exit = (req->len >= 1u) && (req->payload[0] != 0u);
            st = bq28z_rom_recover(ctx, attempt_exit);
            (void)bq28z_rom_probe(ctx, &in_rom);
#else
            st = bq28z_bus_recover(ctx);
#endif
            if (max_pay >= 3u) {
                pay[2] = in_rom ? 1u : 0u;
                pay_len = 3u;
            }
            break;
        }

        default:
            st = BQ28Z_ERR_UNSUPPORTED;
            break;
    }

    if (pay_len > max_pay) {
        if (st == BQ28Z_OK) { st = BQ28Z_ERR_OUT_OF_RANGE; }
        pay_len = 2u;
    }
    wr_i16_le(&pay[0], (int16_t)st);
    return bq28z_proto_encode(resp_cmd, req->seq, pay, pay_len, resp_buf, resp_cap);
}

void bq28z_proto_async_init(bq28z_proto_async_t *async) {
    if (!async) { return; }
    bq28z_secure_zero(async, sizeof(*async));
}

#if BQ28Z_ENABLE_ROM_DUMP
static bq28z_status_t async_dump_cb(bq28z_rom_region_t reg, uint32_t addr,
                                    const uint8_t *data, size_t len, void *user) {
    bq28z_proto_async_t *a = (bq28z_proto_async_t *)user;
    size_t cap = (a->max_pay > 7u) ? (size_t)(a->max_pay - 7u) : 0u;
    (void)reg;
    (void)addr;
    if (cap > 256u) { cap = 256u; }
    if (cap > sizeof(a->u.data)) { cap = sizeof(a->u.data); }
    if (len > cap || a->data_len > cap - len) { return BQ28Z_ERR_OUT_OF_RANGE; }
    memcpy(&a->u.data[a->data_len], data, len);
    a->data_len += len;
    return BQ28Z_OK;
}
#endif

static size_t encode_status_only(uint8_t req_cmd, uint8_t req_seq, bq28z_status_t st,
                                 uint8_t *resp_buf, size_t resp_cap) {
    uint8_t pay[2];
    wr_i16_le(&pay[0], (int16_t)st);
    return bq28z_proto_encode((uint8_t)(req_cmd | BQ28Z_PROTO_RESP_MASK),
                              req_seq, pay, 2u, resp_buf, resp_cap);
}

#if BQ28Z_ENABLE_INFO
static void pack_std_info_payload(uint8_t *p, const bq28z_std_info_t *info) {
    wr_i16_le(&p[0],  info->at_rate_ma);
    wr_u16_le(&p[2],  info->at_rate_tte_min);
    wr_u16_le(&p[4],  info->temp_01k);
    wr_u16_le(&p[6],  info->voltage_mv);
    wr_u16_le(&p[8],  info->battery_status);
    wr_i16_le(&p[10], info->current_ma);
    wr_u16_le(&p[12], info->remaining_cap_mah);
    wr_u16_le(&p[14], info->full_charge_cap_mah);
    wr_u16_le(&p[16], info->charging_current_ma);
    wr_u16_le(&p[18], info->charging_voltage_mv);
    wr_u16_le(&p[20], info->avg_tte_min);
    wr_u16_le(&p[22], info->avg_ttf_min);
    wr_i16_le(&p[24], info->standby_current_ma);
    wr_u16_le(&p[26], info->standby_tte_min);
    wr_i16_le(&p[28], info->max_load_current_ma);
    wr_u16_le(&p[30], info->max_load_tte_min);
    wr_i16_le(&p[32], info->avg_power_10mw);
    wr_u16_le(&p[34], info->btp_discharge_set_mah);
    wr_u16_le(&p[36], info->btp_charge_set_mah);
    wr_u16_le(&p[38], info->cycle_count);
    wr_u16_le(&p[40], info->rsoc_pct);
    wr_u16_le(&p[42], info->soh_pct);
    wr_u16_le(&p[44], info->design_cap_mah);
}
#endif

bq28z_status_t bq28z_proto_dispatch_start(bq28z_ctx_t *ctx,
                                          bq28z_proto_session_t *sess,
                                          bq28z_proto_async_t *async,
                                          const bq28z_proto_frame_t *req,
                                          uint8_t *resp_buf, size_t resp_cap,
                                          size_t *resp_len_out) {
    size_t cap_pay;
    uint16_t max_pay = (uint16_t)BQ28Z_PROTO_MAX_PAYLOAD;
    bq28z_status_t st = BQ28Z_ERR_UNSUPPORTED;

    if (!bq28z_ctx_is_valid(ctx) || !async || !req || !resp_buf || !resp_len_out ||
        resp_cap < (BQ28Z_PROTO_HDR_LEN + 2u + BQ28Z_PROTO_CRC_LEN)) {
        if (resp_len_out) { *resp_len_out = 0u; }
        return BQ28Z_ERR_INVALID_ARG;
    }
    *resp_len_out = 0u;
    if (async->active != 0u) {
        return BQ28Z_ERR_BUSY;
    }
    cap_pay = resp_cap - BQ28Z_PROTO_HDR_LEN - BQ28Z_PROTO_CRC_LEN;
    if (cap_pay < (size_t)max_pay) { max_pay = (uint16_t)cap_pay; }
    if (req->len > BQ28Z_PROTO_MAX_PAYLOAD) {
        *resp_len_out = encode_status_only(req->cmd, req->seq, BQ28Z_ERR_OUT_OF_RANGE,
                                           resp_buf, resp_cap);
        return BQ28Z_OK;
    }

    if (sess &&
        req->cmd != (uint8_t)BQ28Z_CMD_PING &&
        req->cmd != (uint8_t)BQ28Z_CMD_HANDSHAKE &&
        req->cmd != (uint8_t)BQ28Z_CMD_DISCONNECT) {
        uint32_t need_cap;
        if (!sess->active) {
            *resp_len_out = encode_status_only(req->cmd, req->seq, BQ28Z_ERR_NO_SESSION,
                                               resp_buf, resp_cap);
            return BQ28Z_OK;
        }
        need_cap = required_cap_for_cmd(req->cmd);
        if (need_cap != 0u && (sess->negotiated_caps & need_cap) == 0u) {
            *resp_len_out = encode_status_only(req->cmd, req->seq, BQ28Z_ERR_UNSUPPORTED,
                                               resp_buf, resp_cap);
            return BQ28Z_OK;
        }
        if (sess->negotiated_max_payload > 0u && sess->negotiated_max_payload < max_pay) {
            max_pay = sess->negotiated_max_payload;
        }
        if (req->len > max_pay) {
            *resp_len_out = encode_status_only(req->cmd, req->seq, BQ28Z_ERR_OUT_OF_RANGE,
                                               resp_buf, resp_cap);
            return BQ28Z_OK;
        }
    }

    memset(async, 0, sizeof(*async));
    async->req_cmd = req->cmd;
    async->req_seq = req->seq;
    async->max_pay = max_pay;

    switch ((bq28z_proto_cmd_t)req->cmd) {
#if BQ28Z_ENABLE_INFO
        case BQ28Z_CMD_GET_INFO:
            if (max_pay < 48u) {
                st = BQ28Z_ERR_OUT_OF_RANGE;
            } else {
                st = bq28z_info_read_std_start(ctx, &async->u.std_info);
            }
            break;
#endif
#if BQ28Z_ENABLE_SECURITY
        case BQ28Z_CMD_UNLOCK:
            if (req->len < 9u || req->payload[8] < 1u || req->payload[8] > 3u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint32_t uk = rd_u32_le(&req->payload[0]);
                uint32_t fk = rd_u32_le(&req->payload[4]);
                uint8_t mode = req->payload[8];
                st = bq28z_sec_unlock_start(ctx, uk, fk, mode);
                bq28z_secure_zero(&uk, sizeof(uk));
                bq28z_secure_zero(&fk, sizeof(fk));
            }
            break;
        case BQ28Z_CMD_SEAL:
            st = bq28z_sec_seal_start(ctx);
            break;
#endif
#if BQ28Z_ENABLE_DF_READ
        case BQ28Z_CMD_READ_DF:
            if (req->len < 4u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint16_t addr = rd_u16_le(&req->payload[0]);
                uint16_t len = rd_u16_le(&req->payload[2]);
                uint16_t lim = (max_pay > 2u) ? (uint16_t)(max_pay - 2u) : 0u;
                if (len == 0u || len > lim || len > sizeof(async->u.data)) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    async->expected_len = len;
                    st = bq28z_df_read_start(ctx, addr, async->u.data, len);
                }
            }
            break;
#endif
#if BQ28Z_ENABLE_DF_WRITE
        case BQ28Z_CMD_WRITE_DF:
            if (req->len < 3u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                uint16_t addr = rd_u16_le(&req->payload[0]);
                size_t dlen = (size_t)(req->len - 2u);
                if (dlen > sizeof(async->u.data)) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    memcpy(async->u.data, &req->payload[2], dlen);
                    st = bq28z_df_write_start(ctx, addr, async->u.data, dlen);
                }
            }
            break;
        case BQ28Z_CMD_SET_PARAM:
            if (req->len < 5u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_df_param_id_t pid = (bq28z_df_param_id_t)req->payload[0];
                int32_t sval = (int32_t)rd_u32_le(&req->payload[1]);
                const bq28z_df_param_desc_t *desc = bq28z_profile_get_df_param(ctx->profile, pid);
                if (!desc || desc->size == 0u) {
                    st = BQ28Z_ERR_UNSUPPORTED;
                } else if (desc->size == 1u) {
                    if ((desc->is_signed && (sval < -128 || sval > 127)) ||
                        (!desc->is_signed && (sval < 0 || sval > 255))) {
                        st = BQ28Z_ERR_OUT_OF_RANGE;
                    } else {
                        async->u.data[0] = (uint8_t)(sval & 0xFF);
                        st = bq28z_df_write_start(ctx, desc->addr, async->u.data, 1u);
                    }
                } else if (desc->size == 2u) {
                    if ((desc->is_signed && (sval < -32768 || sval > 32767)) ||
                        (!desc->is_signed && (sval < 0 || sval > 65535))) {
                        st = BQ28Z_ERR_OUT_OF_RANGE;
                    } else {
                        uint16_t u16 = (uint16_t)sval;
                        async->u.data[0] = (uint8_t)(u16 & 0xFFu);
                        async->u.data[1] = (uint8_t)(u16 >> 8u);
                        st = bq28z_df_write_start(ctx, desc->addr, async->u.data, 2u);
                    }
                } else if (desc->size == 4u) {
                    uint32_t u32 = (uint32_t)sval;
                    async->u.data[0] = (uint8_t)(u32 & 0xFFu);
                    async->u.data[1] = (uint8_t)((u32 >> 8u) & 0xFFu);
                    async->u.data[2] = (uint8_t)((u32 >> 16u) & 0xFFu);
                    async->u.data[3] = (uint8_t)((u32 >> 24u) & 0xFFu);
                    st = bq28z_df_write_start(ctx, desc->addr, async->u.data, 4u);
                } else {
                    st = BQ28Z_ERR_UNSUPPORTED;
                }
            }
            break;
#endif
#if BQ28Z_ENABLE_ROM_DUMP
        case BQ28Z_CMD_ROM_DUMP:
            if (req->len < 7u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_rom_region_t reg = (bq28z_rom_region_t)req->payload[0];
                uint32_t off = rd_u32_le(&req->payload[1]);
                uint16_t len = rd_u16_le(&req->payload[5]);
                uint16_t max_dump = (max_pay > 7u) ? (uint16_t)(max_pay - 7u) : 0u;
                const bq28z_rom_region_desc_t *rd = bq28z_profile_get_rom_region(ctx->profile, reg);
                if (max_dump > 256u) { max_dump = 256u; }
                if (!rd || len == 0u || len > max_dump) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    async->dump_region = (uint8_t)reg;
                    async->dump_start_addr = rd->start_addr + off;
                    async->data_len = 0u;
                    st = bq28z_rom_dump_start(ctx, reg, off, len, async_dump_cb, async);
                }
            }
            break;
#endif
#if BQ28Z_ENABLE_ROM_FLASH
        case BQ28Z_CMD_ROM_FLASH_BEGIN:
            if (req->len < 1u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bool erase_df = (req->payload[0] & 0x01u) != 0u;
                bool erase_if = (req->payload[0] & 0x02u) != 0u;
                st = bq28z_rom_flash_begin_start(ctx, erase_df, erase_if);
            }
            break;
        case BQ28Z_CMD_ROM_FLASH_DATA:
            if (req->len < 6u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                bq28z_rom_region_t reg = (bq28z_rom_region_t)req->payload[0];
                uint32_t addr = rd_u32_le(&req->payload[1]);
                size_t dlen = (size_t)(req->len - 5u);
                if (dlen > sizeof(async->u.data)) {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                } else {
                    memcpy(async->u.data, &req->payload[5], dlen);
                    st = bq28z_rom_flash_write_start(ctx, reg, addr, async->u.data, dlen);
                }
            }
            break;
        case BQ28Z_CMD_ROM_FLASH_END:
            if (req->len < 1u) {
                st = BQ28Z_ERR_INVALID_ARG;
            } else {
                st = bq28z_rom_flash_end_start(ctx, req->payload[0] != 0u);
            }
            break;
#endif
        default:
            /* Immediate / fast commands finish synchronously without blocking delays */
            *resp_len_out = bq28z_proto_dispatch_session(ctx, sess, req, resp_buf, resp_cap);
            return BQ28Z_OK;
    }

    if (st == BQ28Z_IN_PROGRESS) {
        async->active = 1u;
        async->phase = 1u;
        return BQ28Z_IN_PROGRESS;
    }
    *resp_len_out = encode_status_only(req->cmd, req->seq, st, resp_buf, resp_cap);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_proto_dispatch_poll(bq28z_ctx_t *ctx,
                                         bq28z_proto_async_t *async,
                                         uint8_t *resp_buf, size_t resp_cap,
                                         size_t *resp_len_out) {
    uint8_t pay[BQ28Z_PROTO_MAX_PAYLOAD];
    uint16_t pay_len = 2u;
    uint8_t resp_cmd;
    bq28z_status_t st;

    if (!bq28z_ctx_is_valid(ctx) || !async || !resp_buf || !resp_len_out ||
        resp_cap < (BQ28Z_PROTO_HDR_LEN + 2u + BQ28Z_PROTO_CRC_LEN)) {
        if (resp_len_out) { *resp_len_out = 0u; }
        return BQ28Z_ERR_INVALID_ARG;
    }
    *resp_len_out = 0u;
    if (async->active == 0u) {
        return BQ28Z_OK;
    }

    if (bq28z_task_is_busy(ctx)) {
        st = bq28z_task_step(ctx);
        if (st == BQ28Z_IN_PROGRESS) {
            return BQ28Z_IN_PROGRESS;
        }
    } else {
        /* Main superloop bq28z_poll() already finished this async op */
        st = ctx->last_status;
    }

    resp_cmd = (uint8_t)(async->req_cmd | BQ28Z_PROTO_RESP_MASK);

#if BQ28Z_ENABLE_SECURITY
    if (async->req_cmd == (uint8_t)BQ28Z_CMD_UNLOCK) {
        if (async->phase == 1u) {
            async->saved_status = (int16_t)st;
#if BQ28Z_ENABLE_INFO
            if (async->max_pay >= 3u) {
                async->data_len = 0u;
                if (bq28z_mac_read_start(ctx, 0x0054u, async->u.data, 4u,
                                         &async->data_len) == BQ28Z_IN_PROGRESS) {
                    async->phase = 2u;
                    return BQ28Z_IN_PROGRESS;
                }
            }
#endif
            wr_i16_le(&pay[0], async->saved_status);
            if (async->max_pay >= 3u &&
                (resp_cap - BQ28Z_PROTO_HDR_LEN - BQ28Z_PROTO_CRC_LEN) >= 3u) {
                pay[2] = (uint8_t)BQ28Z_SEC_RESERVED;
                pay_len = 3u;
            }
            async->active = 0u;
            async->phase = 0u;
            *resp_len_out = bq28z_proto_encode(resp_cmd, async->req_seq,
                                               pay, pay_len, resp_buf, resp_cap);
            return BQ28Z_OK;
        }
        /* phase == 2u: finished reading OperationStatus */
        {
            bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
            if (st == BQ28Z_OK && async->data_len >= 2u) {
                uint32_t raw = (uint32_t)async->u.data[0] | ((uint32_t)async->u.data[1] << 8u);
                if (async->data_len >= 4u) {
                    raw |= ((uint32_t)async->u.data[2] << 16u) |
                           ((uint32_t)async->u.data[3] << 24u);
                }
                sec = (bq28z_sec_state_t)((raw >> ctx->profile->op_status_sec_shift) & 0x03u);
            }
            wr_i16_le(&pay[0], async->saved_status);
            if (async->max_pay >= 3u &&
                (resp_cap - BQ28Z_PROTO_HDR_LEN - BQ28Z_PROTO_CRC_LEN) >= 3u) {
                pay[2] = (uint8_t)sec;
                pay_len = 3u;
            }
            async->active = 0u;
            async->phase = 0u;
            *resp_len_out = bq28z_proto_encode(resp_cmd, async->req_seq,
                                               pay, pay_len, resp_buf, resp_cap);
            return BQ28Z_OK;
        }
    }
#endif

    if (st == BQ28Z_OK) {
        switch ((bq28z_proto_cmd_t)async->req_cmd) {
#if BQ28Z_ENABLE_INFO
            case BQ28Z_CMD_GET_INFO:
                if (async->max_pay >= 48u) {
                    pack_std_info_payload(&pay[2], &async->u.std_info);
                    pay_len = 48u;
                } else {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                }
                break;
#endif
#if BQ28Z_ENABLE_DF_READ
            case BQ28Z_CMD_READ_DF:
                if (async->expected_len <= (uint16_t)(async->max_pay - 2u)) {
                    memcpy(&pay[2], async->u.data, async->expected_len);
                    pay_len = (uint16_t)(2u + async->expected_len);
                } else {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                }
                break;
#endif
#if BQ28Z_ENABLE_ROM_DUMP
            case BQ28Z_CMD_ROM_DUMP:
                if (async->max_pay >= 7u &&
                    async->data_len <= (size_t)(async->max_pay - 7u)) {
                    pay[2] = async->dump_region;
                    wr_u32_le(&pay[3], async->dump_start_addr);
                    if (async->data_len > 0u) {
                        memcpy(&pay[7], async->u.data, async->data_len);
                    }
                    pay_len = (uint16_t)(7u + async->data_len);
                } else {
                    st = BQ28Z_ERR_OUT_OF_RANGE;
                }
                break;
#endif
            default:
                break;
        }
    }

    {
        size_t avail_pay = resp_cap - BQ28Z_PROTO_HDR_LEN - BQ28Z_PROTO_CRC_LEN;
        if ((size_t)pay_len > avail_pay) {
            if (st == BQ28Z_OK) { st = BQ28Z_ERR_OUT_OF_RANGE; }
            pay_len = 2u;
        }
    }
    async->active = 0u;
    async->phase = 0u;
    wr_i16_le(&pay[0], (int16_t)st);
    *resp_len_out = bq28z_proto_encode(resp_cmd, async->req_seq,
                                       pay, pay_len, resp_buf, resp_cap);
    return BQ28Z_OK;
}

size_t bq28z_proto_dispatch(bq28z_ctx_t *ctx, const bq28z_proto_frame_t *req,
                            uint8_t *resp_buf, size_t resp_cap) {
    return bq28z_proto_dispatch_session(ctx, NULL, req, resp_buf, resp_cap);
}
