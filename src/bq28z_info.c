#include "bq28z/bq28z.h"
#include "bq28z/bq28z_endian.h"
#include "internal/bq28z_internal.h"
#include <string.h>

static uint16_t rd_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}
static uint16_t rd_u16_be(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}
static int16_t rd_i16_le(const uint8_t *p) { return (int16_t)rd_u16_le(p); }
static uint32_t rd_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static bq28z_status_t read_std_block(bq28z_ctx_t *ctx, uint8_t start_reg,
                                     uint8_t *rx, size_t len) {
    bq28z_status_t st = ctx->hal.i2c_write_read(ctx->hal.user_ctx,
                                                ctx->profile->normal_addr7,
                                                &start_reg, 1u, rx, len);
    if (st == BQ28Z_ERR_I2C_BUS && ctx->hal.i2c_bus_recover) {
        (void)ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
        st = ctx->hal.i2c_write_read(ctx->hal.user_ctx,
                                     ctx->profile->normal_addr7,
                                     &start_reg, 1u, rx, len);
    }
    ctx->last_status = st;
    return st;
}

bq28z_status_t bq28z_info_read_std_start(bq28z_ctx_t *ctx, bq28z_std_info_t *out) {
    if (!bq28z_ctx_is_valid(ctx) || !out) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    memset(out, 0, sizeof(*out));
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_TELEMETRY);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_INFO_STD;
    ctx->async_step = 0u;
    ctx->mode.telem.std_out = out;
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_info_step_internal(bq28z_ctx_t *ctx, uint32_t now) {
    uint8_t *buf = (uint8_t *)ctx->scratch_aligned;
    bq28z_std_info_t *out = ctx->mode.telem.std_out;
    bq28z_status_t st;
    (void)now;

    switch (ctx->async_step) {
        case 0u:
            if ((st = read_std_block(ctx, 0x02u, buf, 12u)) != BQ28Z_OK) { return st; }
            out->at_rate_ma      = rd_i16_le(&buf[0]);
            out->at_rate_tte_min = rd_u16_le(&buf[2]);
            out->temp_01k        = rd_u16_le(&buf[4]);
            out->voltage_mv      = rd_u16_le(&buf[6]);
            out->battery_status  = rd_u16_le(&buf[8]);
            out->current_ma      = rd_i16_le(&buf[10]);
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        case 1u:
            /* 0x10..0x13 (RemCap, FCC), 0x14 (ChgCurr), 0x15 (ChgVolt), 0x16..0x25 (TTE..BTP) */
            if ((st = read_std_block(ctx, 0x10u, buf, 4u)) != BQ28Z_OK) { return st; }
            out->remaining_cap_mah     = rd_u16_le(&buf[0]);
            out->full_charge_cap_mah   = rd_u16_le(&buf[2]);
            if ((st = bq28z_read_std_u16_internal(ctx, 0x14u, &out->charging_current_ma)) != BQ28Z_OK) { return st; }
            if ((st = bq28z_read_std_u16_internal(ctx, 0x15u, &out->charging_voltage_mv)) != BQ28Z_OK) { return st; }
            if ((st = read_std_block(ctx, 0x16u, buf, 16u)) != BQ28Z_OK) { return st; }
            out->avg_tte_min           = rd_u16_le(&buf[0]);
            out->avg_ttf_min           = rd_u16_le(&buf[2]);
            out->standby_current_ma    = rd_i16_le(&buf[4]);
            out->standby_tte_min       = rd_u16_le(&buf[6]);
            out->max_load_current_ma   = rd_i16_le(&buf[8]);
            out->max_load_tte_min      = rd_u16_le(&buf[10]);
            out->avg_power_10mw        = rd_i16_le(&buf[12]);
            out->btp_discharge_set_mah = rd_u16_le(&buf[14]);
            ctx->async_step = 2u;
            return BQ28Z_IN_PROGRESS;
        case 2u:
            (void)bq28z_read_std_u16_internal(ctx, 0x26u, &out->btp_charge_set_mah);
            if ((st = read_std_block(ctx, 0x2Au, buf, 6u)) != BQ28Z_OK) { return st; }
            out->cycle_count = rd_u16_le(&buf[0]);
            out->rsoc_pct    = rd_u16_le(&buf[2]);
            out->soh_pct     = rd_u16_le(&buf[4]);
            ctx->async_step = 3u;
            return BQ28Z_IN_PROGRESS;
        default:
            return bq28z_read_std_u16_internal(ctx, 0x3Cu, &out->design_cap_mah);
    }
}

bq28z_status_t bq28z_info_read_std(bq28z_ctx_t *ctx, bq28z_std_info_t *out) {
    bq28z_status_t st = bq28z_info_read_std_start(ctx, out);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_info_read_identity(bq28z_ctx_t *ctx, bq28z_identity_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st;
    if (!ctx || !out) { return BQ28Z_ERR_INVALID_ARG; }
    memset(out, 0, sizeof(*out));

    if ((st = bq28z_mac_read(ctx, 0x0001u, buf, sizeof(buf), &n)) != BQ28Z_OK) { return st; }
    if (n >= 2u) { out->device_type = rd_u16_le(buf); }
    if ((st = bq28z_mac_read(ctx, 0x0002u, buf, sizeof(buf), &n)) != BQ28Z_OK) { return st; }
    if (n >= 11u) {
        out->fw_version  = rd_u16_be(&buf[2]);
        out->fw_build    = rd_u16_be(&buf[4]);
        out->fw_type     = rd_u16_be(&buf[6]);
        out->it_version  = rd_u16_be(&buf[8]);
        out->fw_reserved = buf[10];
        if (n >= 12u) { out->fw_edition = buf[11]; }
    }
    if (bq28z_mac_read(ctx, 0x0003u, buf, sizeof(buf), &n) == BQ28Z_OK && n >= 2u) {
        out->hw_version = rd_u16_le(buf);
    }
    if (bq28z_mac_read(ctx, 0x0006u, buf, sizeof(buf), &n) == BQ28Z_OK && n >= 2u) {
        out->chem_id = rd_u16_le(buf);
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_op_status(bq28z_ctx_t *ctx, uint32_t *raw_out,
                                         bq28z_sec_state_t *sec_out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    uint32_t raw;
    bq28z_status_t st;
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    if ((st = bq28z_mac_read(ctx, 0x0054u, buf, sizeof(buf), &n)) != BQ28Z_OK) { return st; }
    if (n < 2u) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    raw = (n >= 4u) ? rd_u32_le(buf) : (uint32_t)rd_u16_le(buf);
    if (raw_out) { *raw_out = raw; }
    if (sec_out) {
        *sec_out = (bq28z_sec_state_t)((raw >> ctx->profile->op_status_sec_shift) & 0x03u);
    }
    return BQ28Z_OK;
}

#if BQ28Z_ENABLE_EXT_STATUS
static void copy_len_str(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap) {
    size_t n = 0u;
    if (!dst || dst_cap == 0u) { return; }
    if (src && src_len > 0u) {
        n = src[0];
        if (n > src_len - 1u) { n = src_len - 1u; }
        if (n >= dst_cap) { n = dst_cap - 1u; }
        if (n > 0u) { memcpy(dst, &src[1], n); }
    }
    dst[n] = '\0';
}

static bq28z_status_t read_mac_u32(bq28z_ctx_t *ctx, uint16_t subcmd, uint32_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st = bq28z_mac_read(ctx, subcmd, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) { return st; }
    if (n < 2u) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    *out = (n >= 4u) ? rd_u32_le(buf) : (uint32_t)rd_u16_le(buf);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_ext_status(bq28z_ctx_t *ctx, bq28z_ext_status_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    uint32_t tmp32 = 0u;
    bq28z_status_t st;
    if (!ctx || !out) { return BQ28Z_ERR_INVALID_ARG; }
    memset(out, 0, sizeof(*out));

    if ((st = bq28z_info_read_identity(ctx, &out->id)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0050u, &out->safety_alert)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0051u, &out->safety_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0052u, &out->pf_alert)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0053u, &out->pf_status)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_info_read_op_status(ctx, &out->operation_status, &out->sec_state)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0055u, &out->charging_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0056u, &out->gauging_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0057u, &tmp32)) != BQ28Z_OK) { return st; }
    out->manufacturing_status = (uint16_t)(tmp32 & 0xFFFFu);

    if (bq28z_mac_read(ctx, 0x0070u, buf, sizeof(buf), &n) == BQ28Z_OK && n > 0u) {
        memcpy(out->strings.mfg_info, buf, n);
        out->strings.mfg_info_len = (uint8_t)n;
    }
    if ((st = bq28z_mac_read(ctx, 0x0071u, buf, sizeof(buf), &n)) != BQ28Z_OK) { return st; }
    if (n >= 20u) {
        out->da1.cell1_mv = rd_u16_le(&buf[0]);
        out->da1.cell2_mv = rd_u16_le(&buf[2]);
        out->da1.bat_mv   = rd_u16_le(&buf[8]);
        out->da1.pack_mv  = rd_u16_le(&buf[10]);
        out->da1.cell1_ma = rd_i16_le(&buf[12]);
        out->da1.cell2_ma = rd_i16_le(&buf[14]);
        if (n >= 32u) {
            out->da1.cell1_power_10mw = rd_i16_le(&buf[20]);
            out->da1.cell2_power_10mw = rd_i16_le(&buf[22]);
            out->da1.power_10mw       = rd_i16_le(&buf[28]);
            out->da1.avg_power_10mw   = rd_i16_le(&buf[30]);
        }
    }
    if (bq28z_mac_read(ctx, 0x0072u, buf, sizeof(buf), &n) == BQ28Z_OK && n >= 8u) {
        out->da2.int_temp_01k  = rd_u16_le(&buf[0]);
        out->da2.ts1_temp_01k  = rd_u16_le(&buf[2]);
        out->da2.cell_temp_01k = rd_u16_le(&buf[4]);
        out->da2.fet_temp_01k  = rd_u16_le(&buf[6]);
    }
    if (bq28z_mac_read(ctx, 0x0073u, buf, sizeof(buf), &n) == BQ28Z_OK && n >= 28u) {
        out->it.true_rem_q_mah = rd_u16_le(&buf[0]);
        out->it.true_rem_e_cwh = rd_u16_le(&buf[2]);
        out->it.init_q_mah     = rd_u16_le(&buf[4]);
        out->it.init_e_cwh     = rd_u16_le(&buf[6]);
        out->it.t_sim_01k      = rd_u16_le(&buf[8]);
        out->it.t_ambient_01k  = rd_u16_le(&buf[10]);
        out->it.ra_scale       = rd_u16_le(&buf[12]);
        out->it.comp_res       = rd_u16_le(&buf[14]);
        out->it.dod0_cell1     = rd_u16_le(&buf[16]);
        out->it.dod0_cell2     = rd_u16_le(&buf[18]);
        out->it.qmax_cell1_mah = rd_u16_le(&buf[20]);
        out->it.qmax_cell2_mah = rd_u16_le(&buf[22]);
        out->it.state_time_s   = rd_u32_le(&buf[24]);
    }
    {
        const bq28z_df_param_desc_t *sn =
            bq28z_profile_get_df_param(ctx->profile, BQ28Z_DF_PARAM_SERIAL_NUMBER);
        if (sn && sn->addr != 0u && sn->size >= 2u &&
            bq28z_mac_read(ctx, sn->addr, buf, sizeof(buf), &n) == BQ28Z_OK && n >= 2u) {
            out->strings.serial_number = rd_u16_le(buf);
        }
    }
    if (ctx->profile->device_type == 0x2610u && ctx->profile->fw_version == 0x0017u) {
        if (bq28z_mac_read(ctx, 0x406Bu, buf, sizeof(buf), &n) == BQ28Z_OK && n > 1u) {
            copy_len_str(buf, n, out->strings.manufacturer_name, sizeof(out->strings.manufacturer_name));
        }
        if (bq28z_mac_read(ctx, 0x4080u, buf, sizeof(buf), &n) == BQ28Z_OK && n > 1u) {
            copy_len_str(buf, n, out->strings.device_name, sizeof(out->strings.device_name));
        }
    }
    return BQ28Z_OK;
}
#endif

bq28z_status_t bq28z_info_read_fast(bq28z_ctx_t *ctx, bq28z_fast_info_t *out) {
    uint8_t *buf;
    uint8_t mac[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx) || !out) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    memset(out, 0, sizeof(*out));
    buf = (uint8_t *)ctx->scratch_aligned;

    if ((st = read_std_block(ctx, 0x06u, buf, 8u)) != BQ28Z_OK) { return st; }
    out->temp_01k       = bq28z_read_le16(&buf[0]);
    out->voltage_mv     = bq28z_read_le16(&buf[2]);
    out->battery_status = bq28z_read_le16(&buf[4]);
    out->current_ma     = bq28z_read_le16s(&buf[6]);

    if ((st = bq28z_read_std_u16(ctx, 0x14u, &out->charging_current_ma)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_read_std_u16(ctx, 0x15u, &out->charging_voltage_mv)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_read_std_u16(ctx, 0x2Cu, &out->rsoc_pct)) != BQ28Z_OK) { return st; }

    if ((st = bq28z_mac_read(ctx, 0x0051u, mac, sizeof(mac), &n)) != BQ28Z_OK) { return st; }
    if (n < 4u) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    out->safety_status = bq28z_read_le32(mac);
    if ((st = bq28z_mac_read(ctx, 0x0053u, mac, sizeof(mac), &n)) != BQ28Z_OK) { return st; }
    if (n < 4u) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    out->pf_status = bq28z_read_le32(mac);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_slow(bq28z_ctx_t *ctx, bq28z_slow_info_t *out) {
    uint8_t mac[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_identity_t id;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx) || !out) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    memset(out, 0, sizeof(*out));

    if ((st = bq28z_read_std_u16(ctx, 0x2Au, &out->cycle_count)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_read_std_u16(ctx, 0x2Eu, &out->soh_pct)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_read_std_u16(ctx, 0x3Cu, &out->design_cap_mah)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_info_read_identity(ctx, &id)) != BQ28Z_OK) { return st; }
    out->device_type = id.device_type;
    out->fw_version  = id.fw_version;

    if (bq28z_mac_read(ctx, 0x0073u, mac, sizeof(mac), &n) == BQ28Z_OK && n >= 24u) {
        out->qmax_cell1_mah = bq28z_read_le16(&mac[20]);
        out->qmax_cell2_mah = bq28z_read_le16(&mac[22]);
    }
    return BQ28Z_OK;
}

void bq28z_hotplug_init(bq28z_hotplug_t *hp, uint16_t debounce_ms) {
    if (!hp) { return; }
    memset(hp, 0, sizeof(*hp));
    hp->debounce_ms = debounce_ms ? debounce_ms : 50u;
    hp->state = (uint8_t)BQ28Z_HP_ABSENT;
}

bq28z_hotplug_state_t bq28z_hotplug_step(bq28z_ctx_t *ctx, bq28z_hotplug_t *hp,
                                         bool phys_present, uint32_t now_ms) {
    uint16_t v = 0u;
    bq28z_status_t st;
    if (!ctx || !hp) { return BQ28Z_HP_FAULT; }

    if (!phys_present) {
        bq28z_task_cancel(ctx);
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
        ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IDLE;
#endif
#if BQ28Z_ENABLE_ROM_FLASH
        ctx->rom_regions_erased_mask = 0u;
        ctx->rom_regions_written_mask = 0u;
        ctx->rom_bytes_written = 0u;
        ctx->rom_ifib_sig_pending = false;
#endif
        hp->state = (uint8_t)BQ28Z_HP_ABSENT;
        hp->fault_retries = 0u;
        return BQ28Z_HP_ABSENT;
    }

    switch ((bq28z_hotplug_state_t)hp->state) {
        case BQ28Z_HP_ABSENT:
            hp->state = (uint8_t)BQ28Z_HP_DEBOUNCE;
            hp->state_enter_ms = now_ms;
            break;
        case BQ28Z_HP_DEBOUNCE:
            if ((now_ms - hp->state_enter_ms) >= hp->debounce_ms) {
                hp->state = (uint8_t)BQ28Z_HP_PROBE;
            }
            break;
        case BQ28Z_HP_PROBE:
            st = bq28z_read_std_u16(ctx, 0x08u, &v);
            if (st == BQ28Z_OK) {
                hp->state = (uint8_t)BQ28Z_HP_ONLINE;
                hp->fault_retries = 0u;
                ctx->last_status = BQ28Z_OK;
            } else if (st != BQ28Z_ERR_BUSY) {
                hp->state = (uint8_t)BQ28Z_HP_FAULT;
                hp->state_enter_ms = now_ms;
            }
            break;
        case BQ28Z_HP_ONLINE:
            if (ctx->last_status == BQ28Z_ERR_I2C_BUS ||
                ctx->last_status == BQ28Z_ERR_I2C_TIMEOUT ||
                ctx->last_status == BQ28Z_ERR_I2C_NACK) {
                hp->state = (uint8_t)BQ28Z_HP_FAULT;
                hp->state_enter_ms = now_ms;
            }
            break;
        case BQ28Z_HP_FAULT:
            if ((now_ms - hp->state_enter_ms) >= hp->debounce_ms) {
                (void)bq28z_bus_recover(ctx);
                if (hp->fault_retries < 0xFFu) {
                    hp->fault_retries += 1u;
                }
                ctx->last_status = BQ28Z_OK;
                hp->state = (uint8_t)BQ28Z_HP_PROBE;
            }
            break;
        default:
            hp->state = (uint8_t)BQ28Z_HP_ABSENT;
            break;
    }
    return (bq28z_hotplug_state_t)hp->state;
}
