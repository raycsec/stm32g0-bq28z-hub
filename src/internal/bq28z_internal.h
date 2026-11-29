#ifndef BQ28Z_INTERNAL_H
#define BQ28Z_INTERNAL_H

#include "bq28z/bq28z.h"

void bq28z_mode_enter_internal(bq28z_ctx_t *ctx, bq28z_mode_tag_t tag);
bq28z_status_t bq28z_poll_until_done_internal(bq28z_ctx_t *ctx);

bq28z_status_t bq28z_info_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#if BQ28Z_ENABLE_SECURITY
bq28z_status_t bq28z_sec_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif
#if BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_df_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
bq28z_status_t bq28z_rom_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif

#endif
