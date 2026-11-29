#ifndef BQ28Z_API_H
#define BQ28Z_API_H

#include "bq28z.h"

#ifdef __cplusplus
extern "C" {
#endif

/* High-level single-item telemetry getters (compiled only if BQ28Z_ENABLE_INFO=1) */
#if BQ28Z_ENABLE_INFO
bq28z_status_t bq28z_get_voltage_mv(bq28z_ctx_t *ctx, uint16_t *mv_out);
bq28z_status_t bq28z_get_current_ma(bq28z_ctx_t *ctx, int16_t *ma_out);
bq28z_status_t bq28z_get_temperature_01k(bq28z_ctx_t *ctx, uint16_t *temp_01k_out);
bq28z_status_t bq28z_get_temperature_01c(bq28z_ctx_t *ctx, int16_t *temp_01c_out);
bq28z_status_t bq28z_get_rsoc_pct(bq28z_ctx_t *ctx, uint16_t *pct_out);
bq28z_status_t bq28z_get_soh_pct(bq28z_ctx_t *ctx, uint16_t *pct_out);
bq28z_status_t bq28z_get_remaining_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out);
bq28z_status_t bq28z_get_full_charge_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out);
bq28z_status_t bq28z_get_design_cap_mah(bq28z_ctx_t *ctx, uint16_t *mah_out);
bq28z_status_t bq28z_get_cycle_count(bq28z_ctx_t *ctx, uint16_t *cycles_out);
bq28z_status_t bq28z_get_battery_status(bq28z_ctx_t *ctx, uint16_t *status_out);
bq28z_status_t bq28z_get_sec_state(bq28z_ctx_t *ctx, bq28z_sec_state_t *sec_out);
#endif

#if BQ28Z_ENABLE_EXT_STATUS
bq28z_status_t bq28z_get_cell_voltages_mv(bq28z_ctx_t *ctx,
                                          uint16_t *cell1_mv_out,
                                          uint16_t *cell2_mv_out);
#endif

/* High-level single-item Data Flash parameter readers (compiled only if BQ28Z_ENABLE_DF_READ=1) */
#if BQ28Z_ENABLE_DF_READ
bq28z_status_t bq28z_read_cycle_count_df(bq28z_ctx_t *ctx, uint16_t *cycles_out);
bq28z_status_t bq28z_read_qmax_cells_mah(bq28z_ctx_t *ctx,
                                         int16_t *qmax1_out,
                                         int16_t *qmax2_out);
bq28z_status_t bq28z_read_design_capacity_mah(bq28z_ctx_t *ctx, int16_t *mah_out);
bq28z_status_t bq28z_read_charge_voltage_mv(bq28z_ctx_t *ctx, int16_t *mv_out);
bq28z_status_t bq28z_read_charge_current_ma(bq28z_ctx_t *ctx,
                                            int16_t *low_ma_out,
                                            int16_t *med_ma_out,
                                            int16_t *high_ma_out);
#endif

/* High-level single-item Data Flash parameter writers (compiled only if BQ28Z_ENABLE_DF_WRITE=1) */
#if BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_write_cycle_count(bq28z_ctx_t *ctx, uint16_t cycles);
bq28z_status_t bq28z_write_qmax_cells_mah(bq28z_ctx_t *ctx, int16_t qmax1_mah, int16_t qmax2_mah);
bq28z_status_t bq28z_write_design_capacity_mah(bq28z_ctx_t *ctx, int16_t mah);
bq28z_status_t bq28z_write_charge_voltage_mv(bq28z_ctx_t *ctx, int16_t mv);
bq28z_status_t bq28z_write_charge_current_ma(bq28z_ctx_t *ctx,
                                             int16_t low_ma,
                                             int16_t med_ma,
                                             int16_t high_ma);
bq28z_status_t bq28z_write_protections_mask(bq28z_ctx_t *ctx,
                                            uint8_t prot_a, uint8_t prot_b,
                                            uint8_t prot_c, uint8_t prot_d);
#endif

#ifdef __cplusplus
}
#endif

#endif
