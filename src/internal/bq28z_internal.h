#ifndef BQ28Z_INTERNAL_H
#define BQ28Z_INTERNAL_H

#include "bq28z/bq28z.h"

static inline bool bq28z_time_reached(uint32_t now, uint32_t deadline) {
    return (uint32_t)(now - deadline) < 0x80000000u;
}

static inline void bq28z_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    if (!p) { return; }
    while (len > 0u) {
        *p++ = 0u;
        len--;
    }
}

static inline bool bq28z_ctx_is_valid(const bq28z_ctx_t *ctx) {
    return ctx != NULL && ctx->profile != NULL &&
           ctx->hal.i2c_write != NULL && ctx->hal.i2c_read != NULL &&
           ctx->hal.i2c_write_read != NULL && ctx->hal.get_tick_ms != NULL;
}

static inline bq28z_status_t bq28z_ilock_to_status(uint32_t ilock) {
    if ((ilock & BQ28Z_ILOCK_POWER_RAIL) != 0u) { return BQ28Z_ERR_POWER_UNSAFE; }
    if ((ilock & BQ28Z_ILOCK_SEC_INSUFFICIENT) != 0u) { return BQ28Z_ERR_SECURITY; }
    return BQ28Z_ERR_INTERLOCK;
}

void bq28z_mode_enter_internal(bq28z_ctx_t *ctx, bq28z_mode_tag_t tag);
bq28z_status_t bq28z_poll_until_done_internal(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_read_std_u16_internal(bq28z_ctx_t *ctx, uint8_t reg, uint16_t *out);
bq28z_status_t bq28z_mac_cmd_internal(bq28z_ctx_t *ctx, uint16_t subcmd);
bq28z_status_t bq28z_mac_write_internal(bq28z_ctx_t *ctx, uint16_t subcmd,
                                        const uint8_t *data, size_t len);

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
