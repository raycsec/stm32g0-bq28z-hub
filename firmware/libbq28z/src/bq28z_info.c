#include "bq28z.h"
#include <string.h>

static uint16_t rd_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint16_t rd_u16_be(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}

static int16_t rd_i16_le(const uint8_t *p) {
    return (int16_t)rd_u16_le(p);
}

static uint32_t rd_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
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
    return st;
}

static void copy_len_prefixed_str(const uint8_t *src, size_t src_len,
                                  char *dst, size_t dst_cap) {
    size_t n = 0u;
    if (src_len > 0u) {
        n = src[0];
        if (n > src_len - 1u) {
            n = src_len - 1u;
        }
        if (n >= dst_cap) {
            n = dst_cap - 1u;
        }
        if (n > 0u) {
            memcpy(dst, &src[1], n);
        }
    }
    dst[n] = '\0';
}

bq28z_status_t bq28z_info_read_std(bq28z_ctx_t *ctx, bq28z_std_info_t *out) {
    /* Batched contiguous reads minimize I2C START/STOP overhead */
    uint8_t blk_a[12]; /* 0x02..0x0D */
    uint8_t blk_b[24]; /* 0x10..0x27 */
    uint8_t blk_c[6];  /* 0x2A..0x2F */
    uint16_t design_cap = 0u;
    bq28z_status_t st;

    if (!ctx || !out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    st = read_std_block(ctx, 0x02u, blk_a, sizeof(blk_a));
    if (st != BQ28Z_OK) {
        return st;
    }
    st = read_std_block(ctx, 0x10u, blk_b, sizeof(blk_b));
    if (st != BQ28Z_OK) {
        return st;
    }
    st = read_std_block(ctx, 0x2Au, blk_c, sizeof(blk_c));
    if (st != BQ28Z_OK) {
        return st;
    }
    st = bq28z_read_std_u16(ctx, 0x3Cu, &design_cap);
    if (st != BQ28Z_OK) {
        return st;
    }

    out->at_rate_ma            = rd_i16_le(&blk_a[0]);
    out->at_rate_tte_min       = rd_u16_le(&blk_a[2]);
    out->temp_01k              = rd_u16_le(&blk_a[4]);
    out->voltage_mv            = rd_u16_le(&blk_a[6]);
    out->battery_status        = rd_u16_le(&blk_a[8]);
    out->current_ma            = rd_i16_le(&blk_a[10]);

    out->remaining_cap_mah     = rd_u16_le(&blk_b[0]);
    out->full_charge_cap_mah   = rd_u16_le(&blk_b[2]);
    out->charging_current_ma   = rd_u16_le(&blk_b[4]);
    out->charging_voltage_mv   = rd_u16_le(&blk_b[6]);
    out->avg_tte_min           = rd_u16_le(&blk_b[8]);
    out->avg_ttf_min           = rd_u16_le(&blk_b[10]);
    out->standby_current_ma    = rd_i16_le(&blk_b[12]);
    out->standby_tte_min       = rd_u16_le(&blk_b[14]);
    out->max_load_current_ma   = rd_i16_le(&blk_b[16]);
    out->max_load_tte_min      = rd_u16_le(&blk_b[18]);
    out->avg_power_10mw        = rd_i16_le(&blk_b[20]);
    out->btp_discharge_set_mah = rd_u16_le(&blk_b[22]);

    /* 0x26 BTPChargeSet is 2 bytes past 0x24 */
    (void)bq28z_read_std_u16(ctx, 0x26u, &out->btp_charge_set_mah);

    out->cycle_count           = rd_u16_le(&blk_c[0]);
    out->rsoc_pct              = rd_u16_le(&blk_c[2]);
    out->soh_pct               = rd_u16_le(&blk_c[4]);
    out->design_cap_mah        = design_cap;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_identity(bq28z_ctx_t *ctx, bq28z_identity_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st;

    if (!ctx || !out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    st = bq28z_mac_read(ctx, 0x0001u, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (n >= 2u) {
        out->device_type = rd_u16_le(buf);
    }

    st = bq28z_mac_read(ctx, 0x0002u, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) {
        return st;
    }
    /* FWVersion payload is big-endian words: ddDD vvVV bbBB ttTT zzZZ RR EE */
    if (n >= 11u) {
        out->fw_version  = rd_u16_be(&buf[2]);
        out->fw_build    = rd_u16_be(&buf[4]);
        out->fw_type     = rd_u16_be(&buf[6]);
        out->it_version  = rd_u16_be(&buf[8]);
        out->fw_reserved = buf[10];
        if (n >= 12u) {
            out->fw_edition = buf[11];
        }
    }

    st = bq28z_mac_read(ctx, 0x0003u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n >= 2u) {
        out->hw_version = rd_u16_le(buf);
    }

    st = bq28z_mac_read(ctx, 0x0006u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n >= 2u) {
        out->chem_id = rd_u16_le(buf);
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_op_status(bq28z_ctx_t *ctx, uint32_t *raw_out,
                                         bq28z_sec_state_t *sec_out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    uint32_t raw = 0u;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = bq28z_mac_read(ctx, 0x0054u, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (n >= 4u) {
        raw = rd_u32_le(buf);
    } else if (n >= 2u) {
        raw = rd_u16_le(buf);
    }
    if (raw_out) {
        *raw_out = raw;
    }
    if (sec_out) {
        uint8_t sec = (uint8_t)((raw >> ctx->profile->op_status_sec_shift) & 0x03u);
        *sec_out = (bq28z_sec_state_t)sec;
    }
    return BQ28Z_OK;
}

static bq28z_status_t read_mac_u32(bq28z_ctx_t *ctx, uint16_t subcmd, uint32_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st = bq28z_mac_read(ctx, subcmd, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) {
        return st;
    }
    *out = (n >= 4u) ? rd_u32_le(buf) : ((n >= 2u) ? (uint32_t)rd_u16_le(buf) : 0u);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_info_read_ext_status(bq28z_ctx_t *ctx, bq28z_ext_status_t *out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    uint32_t tmp32 = 0u;
    bq28z_status_t st;

    if (!ctx || !out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    st = bq28z_info_read_identity(ctx, &out->id);
    if (st != BQ28Z_OK) {
        return st;
    }

    if ((st = read_mac_u32(ctx, 0x0050u, &out->safety_alert)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0051u, &out->safety_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0052u, &out->pf_alert)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0053u, &out->pf_status)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_info_read_op_status(ctx, &out->operation_status, &out->sec_state)) != BQ28Z_OK) {
        return st;
    }
    if ((st = read_mac_u32(ctx, 0x0055u, &out->charging_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0056u, &out->gauging_status)) != BQ28Z_OK) { return st; }
    if ((st = read_mac_u32(ctx, 0x0057u, &tmp32)) != BQ28Z_OK) { return st; }
    out->manufacturing_status = (uint16_t)(tmp32 & 0xFFFFu);

    st = bq28z_mac_read(ctx, 0x0070u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n > 0u) {
        memcpy(out->strings.mfg_info, buf, n);
        out->strings.mfg_info_len = (uint8_t)n;
    }

    st = bq28z_mac_read(ctx, 0x0071u, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (n >= 20u) {
        out->da1.cell1_mv         = rd_u16_le(&buf[0]);
        out->da1.cell2_mv         = rd_u16_le(&buf[2]);
        out->da1.bat_mv           = rd_u16_le(&buf[8]);
        out->da1.pack_mv          = rd_u16_le(&buf[10]);
        out->da1.cell1_ma         = rd_i16_le(&buf[12]);
        out->da1.cell2_ma         = rd_i16_le(&buf[14]);
        if (n >= 32u) {
            out->da1.cell1_power_10mw = rd_i16_le(&buf[20]);
            out->da1.cell2_power_10mw = rd_i16_le(&buf[22]);
            out->da1.power_10mw       = rd_i16_le(&buf[28]);
            out->da1.avg_power_10mw   = rd_i16_le(&buf[30]);
        }
    }

    st = bq28z_mac_read(ctx, 0x0072u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n >= 8u) {
        out->da2.int_temp_01k  = rd_u16_le(&buf[0]);
        out->da2.ts1_temp_01k  = rd_u16_le(&buf[2]);
        out->da2.cell_temp_01k = rd_u16_le(&buf[4]);
        out->da2.fet_temp_01k  = rd_u16_le(&buf[6]);
    }

    st = bq28z_mac_read(ctx, 0x0073u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n >= 28u) {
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

    /* Block strings from standard I2C block commands (0x20/0x21/0x1C or MAC fallback) */
    (void)bq28z_read_std_u16(ctx, 0x1Cu, &out->strings.serial_number);
    st = bq28z_mac_read(ctx, 0x406Bu, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n > 1u) {
        copy_len_prefixed_str(buf, n, out->strings.manufacturer_name,
                              sizeof(out->strings.manufacturer_name));
    }
    st = bq28z_mac_read(ctx, 0x4080u, buf, sizeof(buf), &n);
    if (st == BQ28Z_OK && n > 1u) {
        copy_len_prefixed_str(buf, n, out->strings.device_name,
                              sizeof(out->strings.device_name));
    }
    return BQ28Z_OK;
}
