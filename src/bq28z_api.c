#include "bq28z/bq28z_api.h"

#if BQ28Z_ENABLE_INFO
bq28z_status_t bq28z_get_voltage_mv(bq28z_ctx_t *ctx, uint16_t *mv_out) {
    return bq28z_read_std_u16(ctx, 0x08u, mv_out);
}

bq28z_status_t bq28z_get_current_ma(bq28z_ctx_t *ctx, int16_t *ma_out) {
    uint16_t raw = 0u;
    bq28z_status_t st;
    if (!ma_out) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_read_std_u16(ctx, 0x0Cu, &raw);
    if (st == BQ28Z_OK) { *ma_out = (int16_t)raw; }
    return st;
}

bq28z_status_t bq28z_get_temperature_01k(bq28z_ctx_t *ctx, uint16_t *temp_01k_out) {
    return bq28z_read_std_u16(ctx, 0x06u, temp_01k_out);
}

bq28z_status_t bq28z_get_temperature_01c(bq28z_ctx_t *ctx, int16_t *temp_01c_out) {
    uint16_t t01k = 0u;
    bq28z_status_t st;
    if (!temp_01c_out) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_read_std_u16(ctx, 0x06u, &t01k);
    if (st == BQ28Z_OK) {
        int32_t c = (int32_t)t01k - 2731;
        if (c < -32768) { c = -32768; }
        if (c > 32767) { c = 32767; }
        *temp_01c_out = (int16_t)c;
    }
    return st;
}

bq28z_status_t bq28z_get_rsoc_pct(bq28z_ctx_t *ctx, uint16_t *pct_out) {
    return bq28z_read_std_u16(ctx, 0x2Cu, pct_out);
}

bq28z_status_t bq28z_get_soh_pct(bq28z_ctx_t *ctx, uint16_t *pct_out) {
    return bq28z_read_std_u16(ctx, 0x2Eu, pct_out);
}

bq28z_status_t bq28z_get_remaining_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out) {
    return bq28z_read_std_u16(ctx, 0x10u, mah_out);
}

bq28z_status_t bq28z_get_full_charge_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out) {
    return bq28z_read_std_u16(ctx, 0x12u, mah_out);
}

bq28z_status_t bq28z_get_design_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out) {
    return bq28z_read_std_u16(ctx, 0x3Cu, mah_out);
}

bq28z_status_t bq28z_get_cycle_count(bq28z_ctx_t *ctx, uint16_t *cycles_out) {
    return bq28z_read_std_u16(ctx, 0x2Au, cycles_out);
}

bq28z_status_t bq28z_get_battery_status(bq28z_ctx_t *ctx, uint16_t *status_out) {
    return bq28z_read_std_u16(ctx, 0x0Au, status_out);
}

bq28z_status_t bq28z_get_sec_state(bq28z_ctx_t *ctx, bq28z_sec_state_t *sec_out) {
    if (!sec_out) { return BQ28Z_ERR_INVALID_ARG; }
    return bq28z_info_read_op_status(ctx, NULL, sec_out);
}
#endif

#if BQ28Z_ENABLE_EXT_STATUS
bq28z_status_t bq28z_get_cell_voltages_mv(bq28z_ctx_t *ctx,
                                          uint16_t *cell1_mv_out,
                                          uint16_t *cell2_mv_out) {
    uint8_t buf[BQ28Z_MAC_BLOCK_MAX];
    size_t n = 0u;
    bq28z_status_t st;
    if (!ctx || (!cell1_mv_out && !cell2_mv_out)) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_mac_read(ctx, 0x0071u, buf, sizeof(buf), &n);
    if (st != BQ28Z_OK) { return st; }
    if (n < 4u) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    if (cell1_mv_out) { *cell1_mv_out = (uint16_t)((uint16_t)buf[0] | ((uint16_t)buf[1] << 8u)); }
    if (cell2_mv_out) { *cell2_mv_out = (uint16_t)((uint16_t)buf[2] | ((uint16_t)buf[3] << 8u)); }
    return BQ28Z_OK;
}
#endif

#if BQ28Z_ENABLE_DF_READ
bq28z_status_t bq28z_read_cycle_count_df(bq28z_ctx_t *ctx, uint16_t *cycles_out) {
    int32_t v = 0;
    bq28z_status_t st;
    if (!cycles_out) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, &v);
    if (st == BQ28Z_OK) { *cycles_out = (uint16_t)v; }
    return st;
}

bq28z_status_t bq28z_read_qmax_cells_mah(bq28z_ctx_t *ctx,
                                         int16_t *qmax1_out,
                                         int16_t *qmax2_out) {
    int32_t v = 0;
    bq28z_status_t st;
    if (!ctx || (!qmax1_out && !qmax2_out)) { return BQ28Z_ERR_INVALID_ARG; }
    if (qmax1_out) {
        if ((st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_QMAX_CELL1, &v)) != BQ28Z_OK) { return st; }
        *qmax1_out = (int16_t)v;
    }
    if (qmax2_out) {
        if ((st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_QMAX_CELL2, &v)) != BQ28Z_OK) { return st; }
        *qmax2_out = (int16_t)v;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_read_design_capacity_mah(bq28z_ctx_t *ctx, int16_t *mah_out) {
    int32_t v = 0;
    bq28z_status_t st;
    if (!mah_out) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH, &v);
    if (st == BQ28Z_OK) { *mah_out = (int16_t)v; }
    return st;
}

bq28z_status_t bq28z_read_charge_voltage_mv(bq28z_ctx_t *ctx, int16_t *mv_out) {
    int32_t v = 0;
    bq28z_status_t st;
    if (!mv_out) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_CHG_VOLTAGE_STD_MV, &v);
    if (st == BQ28Z_OK) { *mv_out = (int16_t)v; }
    return st;
}

bq28z_status_t bq28z_read_charge_current_ma(bq28z_ctx_t *ctx,
                                            int16_t *low_ma_out,
                                            int16_t *med_ma_out,
                                            int16_t *high_ma_out) {
    int32_t v = 0;
    bq28z_status_t st;
    if (!ctx || (!low_ma_out && !med_ma_out && !high_ma_out)) { return BQ28Z_ERR_INVALID_ARG; }
    if (low_ma_out) {
        if ((st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_LOW_MA, &v)) != BQ28Z_OK) { return st; }
        *low_ma_out = (int16_t)v;
    }
    if (med_ma_out) {
        if ((st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_MED_MA, &v)) != BQ28Z_OK) { return st; }
        *med_ma_out = (int16_t)v;
    }
    if (high_ma_out) {
        if ((st = bq28z_df_get_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_HIGH_MA, &v)) != BQ28Z_OK) { return st; }
        *high_ma_out = (int16_t)v;
    }
    return BQ28Z_OK;
}
#endif

#if BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_write_cycle_count(bq28z_ctx_t *ctx, uint16_t cycles) {
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, (int32_t)cycles);
}

bq28z_status_t bq28z_write_qmax_cells_mah(bq28z_ctx_t *ctx, int16_t qmax1_mah, int16_t qmax2_mah) {
    bq28z_status_t st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_QMAX_CELL1, (int32_t)qmax1_mah);
    if (st != BQ28Z_OK) { return st; }
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_QMAX_CELL2, (int32_t)qmax2_mah);
}

bq28z_status_t bq28z_write_design_capacity_mah(bq28z_ctx_t *ctx, int16_t mah) {
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH, (int32_t)mah);
}

bq28z_status_t bq28z_write_charge_voltage_mv(bq28z_ctx_t *ctx, int16_t mv) {
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_CHG_VOLTAGE_STD_MV, (int32_t)mv);
}

bq28z_status_t bq28z_write_charge_current_ma(bq28z_ctx_t *ctx,
                                             int16_t low_ma,
                                             int16_t med_ma,
                                             int16_t high_ma) {
    bq28z_status_t st;
    if ((st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_LOW_MA, (int32_t)low_ma)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_MED_MA, (int32_t)med_ma)) != BQ28Z_OK) { return st; }
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_CHG_CURRENT_STD_HIGH_MA, (int32_t)high_ma);
}

bq28z_status_t bq28z_write_protections_mask(bq28z_ctx_t *ctx,
                                            uint8_t prot_a, uint8_t prot_b,
                                            uint8_t prot_c, uint8_t prot_d) {
    bq28z_status_t st;
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    if ((st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_ENABLED_PROT_A, (int32_t)prot_a)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_ENABLED_PROT_B, (int32_t)prot_b)) != BQ28Z_OK) { return st; }
    if ((st = bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_ENABLED_PROT_C, (int32_t)prot_c)) != BQ28Z_OK) { return st; }
    return bq28z_df_set_param(ctx, BQ28Z_DF_PARAM_ENABLED_PROT_D, (int32_t)prot_d);
}
#endif
