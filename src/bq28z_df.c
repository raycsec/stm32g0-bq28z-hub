#include "internal/bq28z_internal.h"
#include <string.h>

#if BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE

static bool df_range_valid(const bq28z_chip_profile_t *p, uint16_t addr, size_t len) {
    uint32_t start;
    if (!p) { return false; }
    start = p->df_region.start_addr;
    uint32_t end = start + p->df_region.size_bytes;
    return len > 0u &&
           (uint32_t)addr >= start &&
           (uint32_t)addr < end &&
           len <= (size_t)(end - (uint32_t)addr);
}

static uint8_t mac_csum_local(const uint8_t *buf, size_t len) {
    uint8_t s = 0u;
    for (size_t i = 0u; i < len; ++i) { s = (uint8_t)(s + buf[i]); }
    return (uint8_t)(0xFFu - s);
}

static bq28z_status_t read_mac_block_verify(bq28z_ctx_t *ctx, uint16_t addr,
                                            uint8_t *out, size_t want) {
    uint8_t *blk = (uint8_t *)ctx->scratch_aligned;
    uint8_t reg = ctx->profile->mac_cmd_reg;
    uint8_t total_len;
    size_t plen;
    bq28z_status_t st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                                &reg, 1u, blk, 36u);
    if (st != BQ28Z_OK) { return st; }
    if (blk[0] != (uint8_t)(addr & 0xFFu) || blk[1] != (uint8_t)(addr >> 8u)) {
        return BQ28Z_ERR_VERIFY_MISMATCH;
    }
    total_len = blk[35];
    if (total_len < 4u || total_len > 36u) { return BQ28Z_ERR_CHECKSUM; }
    plen = (size_t)(total_len - 4u);
    if (mac_csum_local(blk, 2u + plen) != blk[34]) { return BQ28Z_ERR_CHECKSUM; }
    if (plen < want) { return BQ28Z_ERR_VERIFY_MISMATCH; }
    memcpy(out, &blk[2], want);
    return BQ28Z_OK;
}

#if BQ28Z_ENABLE_DF_READ
bq28z_status_t bq28z_df_read_start(bq28z_ctx_t *ctx, uint16_t addr,
                                   uint8_t *out, size_t len) {
    if (!bq28z_ctx_is_valid(ctx) || !out || !df_range_valid(ctx->profile, addr, len)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_DF);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_DF_READ;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    ctx->mode.df.addr = addr;
    ctx->mode.df.dst = out;
    ctx->mode.df.len = len;
    ctx->mode.df.off = 0u;
    return BQ28Z_IN_PROGRESS;
}
#endif

#if BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_df_write_start(bq28z_ctx_t *ctx, uint16_t addr,
                                    const uint8_t *data, size_t len) {
    uint32_t ilock;
    if (!bq28z_ctx_is_valid(ctx) || !data || !df_range_valid(ctx->profile, addr, len)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_DF_WRITE, true, NULL);
    if (ilock != BQ28Z_ILOCK_NONE) {
        if (ilock & BQ28Z_ILOCK_POWER_RAIL) { return BQ28Z_ERR_POWER_UNSAFE; }
        if (ilock & BQ28Z_ILOCK_SEC_INSUFFICIENT) { return BQ28Z_ERR_SECURITY; }
        return BQ28Z_ERR_INTERLOCK;
    }
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_DF);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_DF_WRITE;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    ctx->mode.df.addr = addr;
    ctx->mode.df.src = data;
    ctx->mode.df.len = len;
    ctx->mode.df.off = 0u;
    return BQ28Z_IN_PROGRESS;
}
#endif

bq28z_status_t bq28z_df_step_internal(bq28z_ctx_t *ctx, uint32_t now) {
    bq28z_status_t st;
    if (!bq28z_time_reached(now, ctx->deadline_ms)) {
        return BQ28Z_IN_PROGRESS;
    }

#if BQ28Z_ENABLE_DF_READ
    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_DF_READ) {
        size_t chunk = ctx->mode.df.len - ctx->mode.df.off;
        uint16_t cur_addr = (uint16_t)(ctx->mode.df.addr + ctx->mode.df.off);
        if (chunk > BQ28Z_MAC_BLOCK_MAX) { chunk = BQ28Z_MAC_BLOCK_MAX; }
        if (ctx->async_step == 0u) {
            if ((st = bq28z_mac_cmd_internal(ctx, cur_addr)) != BQ28Z_OK) { return st; }
            ctx->mode.df.chunk = chunk;
            ctx->deadline_ms = now + 2u;
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        }
        st = read_mac_block_verify(ctx, cur_addr, &ctx->mode.df.dst[ctx->mode.df.off], ctx->mode.df.chunk);
        if (st != BQ28Z_OK) { return st; }
        ctx->mode.df.off += ctx->mode.df.chunk;
        ctx->async_step = 0u;
        return (ctx->mode.df.off >= ctx->mode.df.len) ? BQ28Z_OK : BQ28Z_IN_PROGRESS;
    }
#endif

#if BQ28Z_ENABLE_DF_WRITE
    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_DF_WRITE) {
        uint16_t cur_addr = (uint16_t)(ctx->mode.df.addr + ctx->mode.df.off);
        if (ctx->async_step == 0u) {
            size_t chunk = ctx->mode.df.len - ctx->mode.df.off;
            if (chunk > BQ28Z_MAC_BLOCK_MAX) { chunk = BQ28Z_MAC_BLOCK_MAX; }
            {
                uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_DF_WRITE, false, NULL);
                if (ilock != BQ28Z_ILOCK_NONE) {
                    return bq28z_ilock_to_status(ilock);
                }
            }
            if ((st = bq28z_mac_write_internal(ctx, cur_addr, &ctx->mode.df.src[ctx->mode.df.off], chunk)) != BQ28Z_OK) {
                return st;
            }
            ctx->mode.df.chunk = chunk;
            ctx->deadline_ms = now + ctx->profile->df_commit_delay_ms;
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        }
        if (ctx->async_step == 1u) {
            if ((st = bq28z_mac_cmd_internal(ctx, cur_addr)) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 2u;
            ctx->async_step = 2u;
            return BQ28Z_IN_PROGRESS;
        }
        {
            uint8_t verify[BQ28Z_MAC_BLOCK_MAX];
            st = read_mac_block_verify(ctx, cur_addr, verify, ctx->mode.df.chunk);
            if (st != BQ28Z_OK) { return st; }
            if (memcmp(verify, &ctx->mode.df.src[ctx->mode.df.off], ctx->mode.df.chunk) != 0) {
                return BQ28Z_ERR_VERIFY_MISMATCH;
            }
            ctx->mode.df.off += ctx->mode.df.chunk;
            ctx->async_step = 0u;
            return (ctx->mode.df.off >= ctx->mode.df.len) ? BQ28Z_OK : BQ28Z_IN_PROGRESS;
        }
    }
#endif
    return BQ28Z_ERR_STATE;
}

#if BQ28Z_ENABLE_DF_READ
bq28z_status_t bq28z_df_read(bq28z_ctx_t *ctx, uint16_t addr, uint8_t *out, size_t len) {
    bq28z_status_t st = bq28z_df_read_start(ctx, addr, out, len);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_df_get_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id, int32_t *val_out) {
    const bq28z_df_param_desc_t *desc;
    uint8_t raw[4];
    bq28z_status_t st;
    if (!ctx || !val_out) { return BQ28Z_ERR_INVALID_ARG; }
    desc = bq28z_profile_get_df_param(ctx->profile, param_id);
    if (!desc || (desc->size != 1u && desc->size != 2u && desc->size != 4u)) {
        return BQ28Z_ERR_UNSUPPORTED;
    }
    if ((st = bq28z_df_read(ctx, desc->addr, raw, desc->size)) != BQ28Z_OK) { return st; }
    if (desc->size == 1u) {
        *val_out = desc->is_signed ? (int32_t)(int8_t)raw[0] : (int32_t)raw[0];
    } else if (desc->size == 2u) {
        uint16_t u = (uint16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8u));
        *val_out = desc->is_signed ? (int32_t)(int16_t)u : (int32_t)u;
    } else {
        uint32_t u = (uint32_t)raw[0] | ((uint32_t)raw[1] << 8u) |
                     ((uint32_t)raw[2] << 16u) | ((uint32_t)raw[3] << 24u);
        *val_out = (int32_t)u;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_df_dump(bq28z_ctx_t *ctx, uint16_t start_addr, size_t len,
                             bq28z_rom_chunk_cb_t cb, void *user_ctx) {
    size_t off = 0u;
    if (!ctx || !cb || !df_range_valid(ctx->profile, start_addr, len)) { return BQ28Z_ERR_INVALID_ARG; }
    while (off < len) {
        uint8_t blk[BQ28Z_MAC_BLOCK_MAX];
        size_t chunk = len - off;
        bq28z_status_t st;
        if (chunk > BQ28Z_MAC_BLOCK_MAX) { chunk = BQ28Z_MAC_BLOCK_MAX; }
        if ((st = bq28z_df_read(ctx, (uint16_t)(start_addr + off), blk, chunk)) != BQ28Z_OK) { return st; }
        if ((st = cb(BQ28Z_ROM_REGION_DF, (uint32_t)(start_addr + off), blk, chunk, user_ctx)) != BQ28Z_OK) { return st; }
        off += chunk;
    }
    return BQ28Z_OK;
}
#endif

#if BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_df_write(bq28z_ctx_t *ctx, uint16_t addr, const uint8_t *data, size_t len) {
    bq28z_status_t st = bq28z_df_write_start(ctx, addr, data, len);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_df_set_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id, int32_t value) {
    const bq28z_df_param_desc_t *desc;
    uint8_t raw[4];
    if (!ctx) { return BQ28Z_ERR_INVALID_ARG; }
    desc = bq28z_profile_get_df_param(ctx->profile, param_id);
    if (!desc || (desc->size != 1u && desc->size != 2u && desc->size != 4u)) {
        return BQ28Z_ERR_UNSUPPORTED;
    }
    if (desc->size == 1u) {
        if ((!desc->is_signed && (value < 0 || value > 255)) ||
            (desc->is_signed && (value < -128 || value > 127))) { return BQ28Z_ERR_OUT_OF_RANGE; }
        raw[0] = (uint8_t)((uint32_t)value & 0xFFu);
    } else if (desc->size == 2u) {
        uint16_t u;
        if ((!desc->is_signed && (value < 0 || value > 65535)) ||
            (desc->is_signed && (value < -32768 || value > 32767))) { return BQ28Z_ERR_OUT_OF_RANGE; }
        u = (uint16_t)value;
        raw[0] = (uint8_t)(u & 0xFFu);
        raw[1] = (uint8_t)((u >> 8u) & 0xFFu);
    } else {
        uint32_t u = (uint32_t)value;
        raw[0] = (uint8_t)(u & 0xFFu);
        raw[1] = (uint8_t)((u >> 8u) & 0xFFu);
        raw[2] = (uint8_t)((u >> 16u) & 0xFFu);
        raw[3] = (uint8_t)((u >> 24u) & 0xFFu);
    }
    return bq28z_df_write(ctx, desc->addr, raw, desc->size);
}

bq28z_status_t bq28z_df_restore(bq28z_ctx_t *ctx, uint16_t start_addr, const uint8_t *image, size_t len) {
    return bq28z_df_write(ctx, start_addr, image, len);
}

bq28z_status_t bq28z_df_update_security_keys(bq28z_ctx_t *ctx,
                                             uint32_t new_unseal_key,
                                             uint32_t new_full_access_key,
                                             uint32_t confirm_magic,
                                             uint32_t confirm_magic_repeat) {
    uint8_t payload[8];
    uint8_t verify[8];
    size_t got = 0u;
    uint32_t ilock;
    bq28z_status_t st;

    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    if (confirm_magic != BQ28Z_KEY_CONFIRM_MAGIC ||
        confirm_magic_repeat != BQ28Z_KEY_CONFIRM_MAGIC) { return BQ28Z_ERR_SECURITY; }
    ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_KEY_WRITE, true, NULL);
    if (ilock != BQ28Z_ILOCK_NONE) {
        if (ilock & BQ28Z_ILOCK_POWER_RAIL) { return BQ28Z_ERR_POWER_UNSAFE; }
        if (ilock & BQ28Z_ILOCK_SEC_INSUFFICIENT) { return BQ28Z_ERR_SECURITY; }
        return BQ28Z_ERR_INTERLOCK;
    }

    payload[0] = (uint8_t)(new_unseal_key & 0xFFu);
    payload[1] = (uint8_t)((new_unseal_key >> 8u) & 0xFFu);
    payload[2] = (uint8_t)((new_unseal_key >> 16u) & 0xFFu);
    payload[3] = (uint8_t)((new_unseal_key >> 24u) & 0xFFu);
    payload[4] = (uint8_t)(new_full_access_key & 0xFFu);
    payload[5] = (uint8_t)((new_full_access_key >> 8u) & 0xFFu);
    payload[6] = (uint8_t)((new_full_access_key >> 16u) & 0xFFu);
    payload[7] = (uint8_t)((new_full_access_key >> 24u) & 0xFFu);

    st = bq28z_mac_write(ctx, ctx->profile->security_keys_cmd, payload, sizeof(payload));
    if (st == BQ28Z_OK) {
        ctx->bus_busy = true;
        ctx->async_op = (uint8_t)BQ28Z_ASYNC_WAIT_DELAY;
        ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx) + ctx->profile->df_commit_delay_ms;
        st = bq28z_poll_until_done_internal(ctx);
    }
    if (st == BQ28Z_OK) {
        st = bq28z_mac_read(ctx, ctx->profile->security_keys_cmd, verify, sizeof(verify), &got);
        if (st == BQ28Z_OK) {
            st = (got >= sizeof(payload) && memcmp(verify, payload, sizeof(payload)) == 0)
                     ? BQ28Z_OK : BQ28Z_ERR_VERIFY_MISMATCH;
        }
    }
    bq28z_secure_zero(payload, sizeof(payload));
    bq28z_secure_zero(verify, sizeof(verify));
    bq28z_secure_zero(ctx->scratch_aligned, sizeof(ctx->scratch_aligned));
    return st;
}
#endif
#endif
