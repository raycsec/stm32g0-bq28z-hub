#include "bq28z/bq28z.h"
#include <string.h>

static uint8_t calc_mac_csum(const uint8_t *buf, size_t len) {
    uint8_t sum = 0u;
    for (size_t i = 0u; i < len; ++i) {
        sum = (uint8_t)(sum + buf[i]);
    }
    return (uint8_t)(0xFFu - sum);
}

static bool time_reached(uint32_t now, uint32_t deadline) {
    return (int32_t)(now - deadline) >= 0;
}

static void finish_async(bq28z_ctx_t *ctx, bq28z_status_t st) {
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_NONE;
    ctx->async_step = 0u;
    ctx->bus_busy = false;
    ctx->last_status = st;
    if (ctx->done_cb) {
        ctx->done_cb(st, ctx->done_ctx);
    }
}

void bq28z_mode_enter_internal(bq28z_ctx_t *ctx, bq28z_mode_tag_t tag) {
    /* Zero tagged union on mode transition to prevent stale cross-mode state */
    memset(&ctx->mode, 0, sizeof(ctx->mode));
    ctx->mode_tag = (uint8_t)tag;
}

bq28z_status_t bq28z_poll_until_done_internal(bq28z_ctx_t *ctx) {
    bq28z_status_t st;
    do {
        st = bq28z_poll(ctx, ctx->hal.get_tick_ms(ctx->hal.user_ctx));
        if (st == BQ28Z_IN_PROGRESS && ctx->hal.yield) {
            ctx->hal.yield(ctx->hal.user_ctx);
        }
    } while (st == BQ28Z_IN_PROGRESS);
    return st;
}

uint32_t bq28z_get_compiled_caps(void) {
    return (uint32_t)BQ28Z_COMPILED_CAPS_MASK;
}

bq28z_status_t bq28z_init(bq28z_ctx_t *ctx, const bq28z_hal_t *hal,
                          const bq28z_chip_profile_t *profile) {
    if (!ctx || !hal || !hal->i2c_write || !hal->i2c_read ||
        !hal->i2c_write_read || !hal->get_tick_ms) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->hal = *hal;
    ctx->profile = profile ? profile : bq28z_profile_bq28z610_v017();
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IDLE;
#endif
    return BQ28Z_OK;
}

void bq28z_set_done_cb(bq28z_ctx_t *ctx, bq28z_done_cb_t cb, void *user_ctx) {
    if (!ctx) { return; }
    ctx->done_cb = cb;
    ctx->done_ctx = user_ctx;
}

bool bq28z_task_is_busy(const bq28z_ctx_t *ctx) {
    return ctx && (ctx->bus_busy || ctx->async_op != (uint8_t)BQ28Z_ASYNC_NONE);
}

void bq28z_task_cancel(bq28z_ctx_t *ctx) {
    if (!ctx) { return; }
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_NONE;
    ctx->async_step = 0u;
    ctx->bus_busy = false;
    ctx->last_status = BQ28Z_ERR_ABORTED;
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_IDLE);
}

bq28z_status_t bq28z_bus_recover(bq28z_ctx_t *ctx) {
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    if (!ctx->hal.i2c_bus_recover) { return BQ28Z_ERR_UNSUPPORTED; }
    return ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
}

bq28z_status_t bq28z_read_std_u16(bq28z_ctx_t *ctx, uint8_t reg, uint16_t *out) {
    uint8_t *rx;
    bq28z_status_t st;
    if (!ctx || !out) { return BQ28Z_ERR_INVALID_ARG; }
    rx = (uint8_t *)ctx->scratch_aligned;
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                 &reg, 1u, rx, 2u);
    if (st == BQ28Z_ERR_I2C_BUS && ctx->hal.i2c_bus_recover) {
        (void)ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
        st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                     &reg, 1u, rx, 2u);
    }
    if (st != BQ28Z_OK) { return st; }
    *out = (uint16_t)((uint16_t)rx[0] | ((uint16_t)rx[1] << 8u));
    return BQ28Z_OK;
}

bq28z_status_t bq28z_mac_cmd(bq28z_ctx_t *ctx, uint16_t subcmd) {
    uint8_t tx[3];
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    tx[0] = ctx->profile->mac_cmd_reg;
    tx[1] = (uint8_t)(subcmd & 0xFFu);
    tx[2] = (uint8_t)((subcmd >> 8u) & 0xFFu);
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7, tx, sizeof(tx));
}

bq28z_status_t bq28z_mac_read_start(bq28z_ctx_t *ctx, uint16_t subcmd,
                                    uint8_t *out, size_t max_len, size_t *out_len) {
    bq28z_status_t st;
    if (!ctx || !out || max_len == 0u) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }

    st = bq28z_mac_cmd(ctx, subcmd);
    if (st != BQ28Z_OK) { return st; }

    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_TELEMETRY);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_MAC_READ;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx) + 2u;
    ctx->mode.telem.subcmd = subcmd;
    ctx->mode.telem.out = out;
    ctx->mode.telem.max_len = max_len;
    ctx->mode.telem.out_len = out_len;
    return BQ28Z_IN_PROGRESS;
}

static bq28z_status_t step_mac_read(bq28z_ctx_t *ctx, uint32_t now) {
    uint8_t *blk = (uint8_t *)ctx->scratch_aligned;
    uint8_t reg;
    uint8_t total_len;
    size_t payload_len;
    bq28z_status_t st;

    if (!time_reached(now, ctx->deadline_ms)) {
        return BQ28Z_IN_PROGRESS;
    }
    reg = ctx->profile->mac_cmd_reg;
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                 &reg, 1u, blk, 36u);
    if (st != BQ28Z_OK) { finish_async(ctx, st); return st; }
    if (blk[0] != (uint8_t)(ctx->mode.telem.subcmd & 0xFFu) ||
        blk[1] != (uint8_t)((ctx->mode.telem.subcmd >> 8u) & 0xFFu)) {
        finish_async(ctx, BQ28Z_ERR_VERIFY_MISMATCH);
        return BQ28Z_ERR_VERIFY_MISMATCH;
    }
    total_len = blk[35];
    if (total_len < 4u || total_len > 36u) {
        finish_async(ctx, BQ28Z_ERR_CHECKSUM);
        return BQ28Z_ERR_CHECKSUM;
    }
    payload_len = (size_t)(total_len - 4u);
    if (calc_mac_csum(blk, 2u + payload_len) != blk[34]) {
        finish_async(ctx, BQ28Z_ERR_CHECKSUM);
        return BQ28Z_ERR_CHECKSUM;
    }
    if (payload_len > ctx->mode.telem.max_len) { payload_len = ctx->mode.telem.max_len; }
    if (payload_len > 0u) { memcpy(ctx->mode.telem.out, &blk[2], payload_len); }
    if (ctx->mode.telem.out_len) { *ctx->mode.telem.out_len = payload_len; }
    finish_async(ctx, BQ28Z_OK);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_mac_read(bq28z_ctx_t *ctx, uint16_t subcmd,
                              uint8_t *out, size_t max_len, size_t *out_len) {
    bq28z_status_t st = bq28z_mac_read_start(ctx, subcmd, out, max_len, out_len);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_mac_write(bq28z_ctx_t *ctx, uint16_t subcmd,
                               const uint8_t *data, size_t len) {
    uint8_t *tx;
    uint8_t meta[3];
    bq28z_status_t st;

    if (!ctx || (!data && len > 0u) || len > BQ28Z_MAC_BLOCK_MAX) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    tx = (uint8_t *)ctx->scratch_aligned;
    tx[0] = ctx->profile->mac_cmd_reg;
    tx[1] = (uint8_t)(subcmd & 0xFFu);
    tx[2] = (uint8_t)((subcmd >> 8u) & 0xFFu);
    if (len > 0u) { memcpy(&tx[3], data, len); }

    st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7, tx, 3u + len);
    if (st != BQ28Z_OK) { return st; }

    /* 0x60 = ~(sum(subcmd_lo, subcmd_hi, data...)), 0x61 = len + 4 */
    meta[0] = ctx->profile->mac_checksum_reg;
    meta[1] = calc_mac_csum(&tx[1], 2u + len);
    meta[2] = (uint8_t)(len + 4u);
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7, meta, sizeof(meta));
}

extern bq28z_status_t bq28z_info_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#if BQ28Z_ENABLE_SECURITY
extern bq28z_status_t bq28z_sec_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif
#if BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE
extern bq28z_status_t bq28z_df_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
extern bq28z_status_t bq28z_rom_step_internal(bq28z_ctx_t *ctx, uint32_t now);
#endif

bq28z_status_t bq28z_poll(bq28z_ctx_t *ctx, uint32_t now_ms) {
    bq28z_status_t st;
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }

    if (ctx->hal.i2c_poll) {
        st = ctx->hal.i2c_poll(ctx->hal.user_ctx);
        if (st == BQ28Z_IN_PROGRESS) { return BQ28Z_IN_PROGRESS; }
        if (st != BQ28Z_OK) { finish_async(ctx, st); return st; }
    }

    switch ((bq28z_async_op_t)ctx->async_op) {
        case BQ28Z_ASYNC_NONE:
            return BQ28Z_OK;
        case BQ28Z_ASYNC_WAIT_DELAY:
            if (!time_reached(now_ms, ctx->deadline_ms)) { return BQ28Z_IN_PROGRESS; }
            finish_async(ctx, BQ28Z_OK);
            return BQ28Z_OK;
        case BQ28Z_ASYNC_MAC_READ:
            return step_mac_read(ctx, now_ms);
        case BQ28Z_ASYNC_INFO_STD:
            st = bq28z_info_step_internal(ctx, now_ms);
            if (st != BQ28Z_IN_PROGRESS) { finish_async(ctx, st); }
            return st;
#if BQ28Z_ENABLE_SECURITY
        case BQ28Z_ASYNC_SEC_UNLOCK:
        case BQ28Z_ASYNC_SEC_SEAL:
            st = bq28z_sec_step_internal(ctx, now_ms);
            if (st != BQ28Z_IN_PROGRESS) { finish_async(ctx, st); }
            return st;
#endif
#if BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE
        case BQ28Z_ASYNC_DF_READ:
        case BQ28Z_ASYNC_DF_WRITE:
            st = bq28z_df_step_internal(ctx, now_ms);
            if (st != BQ28Z_IN_PROGRESS) { finish_async(ctx, st); }
            return st;
#endif
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
        case BQ28Z_ASYNC_ROM_DUMP:
        case BQ28Z_ASYNC_ROM_FLASH_BEGIN:
        case BQ28Z_ASYNC_ROM_FLASH_WRITE:
        case BQ28Z_ASYNC_ROM_FLASH_END:
            st = bq28z_rom_step_internal(ctx, now_ms);
            if (st != BQ28Z_IN_PROGRESS) { finish_async(ctx, st); }
            return st;
#endif
        default:
            finish_async(ctx, BQ28Z_ERR_STATE);
            return BQ28Z_ERR_STATE;
    }
}

bq28z_status_t bq28z_task_step(bq28z_ctx_t *ctx) {
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    return bq28z_poll(ctx, ctx->hal.get_tick_ms(ctx->hal.user_ctx));
}
