#ifndef BQ28Z_H
#define BQ28Z_H

#include "bq28z_hal.h"
#include "bq28z_profile.h"
#include "bq28z_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BQ28Z_ROM_STATE_IDLE = 0,
    BQ28Z_ROM_STATE_IN_ROM,
    BQ28Z_ROM_STATE_ERASED,
    BQ28Z_ROM_STATE_WRITING,
    BQ28Z_ROM_STATE_FAILED
} bq28z_rom_state_t;

typedef struct {
    bq28z_hal_t                 hal;
    const bq28z_chip_profile_t *profile;
    uint32_t                    last_sec_fail_tick_ms;
    bool                        has_sec_fail;
    bq28z_rom_state_t           rom_state;
    uint8_t                     rom_regions_written_mask;
    uint32_t                    rom_bytes_written;
    bool                        rom_ifib_sig_pending;
    uint8_t                     rom_ifib_sig[2];
} bq28z_ctx_t;

bq28z_status_t bq28z_init(bq28z_ctx_t *ctx, const bq28z_hal_t *hal,
                          const bq28z_chip_profile_t *profile);

bq28z_status_t bq28z_bus_recover(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_read_std_u16(bq28z_ctx_t *ctx, uint8_t reg, uint16_t *out);
bq28z_status_t bq28z_mac_cmd(bq28z_ctx_t *ctx, uint16_t subcmd);
bq28z_status_t bq28z_mac_read(bq28z_ctx_t *ctx, uint16_t subcmd,
                              uint8_t *out, size_t max_len, size_t *out_len);
bq28z_status_t bq28z_mac_write(bq28z_ctx_t *ctx, uint16_t subcmd,
                               const uint8_t *data, size_t len);

/* Unauthenticated (SEALED) full telemetry */
bq28z_status_t bq28z_info_read_std(bq28z_ctx_t *ctx, bq28z_std_info_t *out);
bq28z_status_t bq28z_info_read_identity(bq28z_ctx_t *ctx, bq28z_identity_t *out);
bq28z_status_t bq28z_info_read_op_status(bq28z_ctx_t *ctx, uint32_t *raw_out,
                                         bq28z_sec_state_t *sec_out);
bq28z_status_t bq28z_info_read_ext_status(bq28z_ctx_t *ctx, bq28z_ext_status_t *out);

/* Security & control engine */
bq28z_status_t bq28z_sec_unseal(bq28z_ctx_t *ctx, uint32_t unseal_key);
bq28z_status_t bq28z_sec_full_access(bq28z_ctx_t *ctx, uint32_t full_access_key);
bq28z_status_t bq28z_sec_unlock_full(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                     uint32_t full_access_key);
bq28z_status_t bq28z_sec_seal(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_reset(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_pf_clear(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_fet_control(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_gauge_en(bq28z_ctx_t *ctx);

/* Data Flash engine */
bq28z_status_t bq28z_df_read(bq28z_ctx_t *ctx, uint16_t addr,
                             uint8_t *out, size_t len);
bq28z_status_t bq28z_df_write(bq28z_ctx_t *ctx, uint16_t addr,
                              const uint8_t *data, size_t len);
bq28z_status_t bq28z_df_get_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t *val_out);
bq28z_status_t bq28z_df_set_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t value);
bq28z_status_t bq28z_df_dump(bq28z_ctx_t *ctx, uint16_t start_addr, size_t len,
                             bq28z_rom_chunk_cb_t cb, void *user_ctx);
bq28z_status_t bq28z_df_restore(bq28z_ctx_t *ctx, uint16_t start_addr,
                                const uint8_t *image, size_t len);
bq28z_status_t bq28z_df_update_security_keys(bq28z_ctx_t *ctx,
                                             uint32_t new_unseal_key,
                                             uint32_t new_full_access_key,
                                             uint32_t confirm_magic,
                                             uint32_t confirm_magic_repeat);

/* ROM Mode engine */
bq28z_status_t bq28z_rom_probe(bq28z_ctx_t *ctx, bool *in_rom_out);
bq28z_status_t bq28z_rom_enter(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_rom_dump(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                              uint32_t offset, uint32_t len,
                              bq28z_rom_chunk_cb_t cb, void *user_ctx);
bq28z_status_t bq28z_rom_flash_begin(bq28z_ctx_t *ctx, bool erase_df, bool erase_if);
bq28z_status_t bq28z_rom_flash_write(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                     uint32_t addr, const uint8_t *data, size_t len);
bq28z_status_t bq28z_rom_flash_end(bq28z_ctx_t *ctx, bool exit_to_fw);
bq28z_status_t bq28z_rom_abort(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_rom_recover(bq28z_ctx_t *ctx, bool attempt_exit_fw);

#ifdef __cplusplus
}
#endif

#endif
