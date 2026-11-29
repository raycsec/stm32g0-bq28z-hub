#include "internal/bq28z_internal.h"

#if BQ28Z_ENABLE_SECURITY



static uint8_t sec_mac_csum(const uint8_t *buf, size_t len) {
    uint8_t s = 0u;
    for (size_t i = 0u; i < len; ++i) {
        s = (uint8_t)(s + buf[i]);
    }
    return (uint8_t)(0xFFu - s);
}

static bq28z_status_t check_cooldown(bq28z_ctx_t *ctx, uint32_t now) {
    if (!ctx->has_sec_fail) { return BQ28Z_OK; }
    if ((now - ctx->last_sec_fail_tick_ms) < ctx->profile->unseal_fail_cooldown_ms) {
        return BQ28Z_ERR_COOLDOWN;
    }
    ctx->has_sec_fail = false;
    return BQ28Z_OK;
}

static void record_sec_fail(bq28z_ctx_t *ctx, uint32_t now) {
    ctx->last_sec_fail_tick_ms = now;
    ctx->has_sec_fail = true;
}

/* stage_mode: 1 = UNSEAL only, 2 = FULL_ACCESS only, 3 = UNSEAL + FULL_ACCESS */
bq28z_status_t bq28z_sec_unlock_start(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                      uint32_t full_access_key, uint8_t stage_mode) {
    uint32_t now;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx) || stage_mode < 1u || stage_mode > 3u) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    now = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    if ((st = check_cooldown(ctx, now)) != BQ28Z_OK) { return st; }

    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_SECURITY);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_SEC_UNLOCK;
    ctx->async_step = 0u;
    ctx->deadline_ms = now;
    ctx->mode.sec.key_unseal = unseal_key;
    ctx->mode.sec.key_fa = full_access_key;
    ctx->mode.sec.target_stage = stage_mode;
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_sec_seal_start(bq28z_ctx_t *ctx) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_SECURITY);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_SEC_SEAL;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    return BQ28Z_IN_PROGRESS;
}

static bq28z_status_t read_sec_state_direct(bq28z_ctx_t *ctx, bq28z_sec_state_t *out) {
    uint8_t *blk = (uint8_t *)ctx->scratch_aligned;
    uint8_t reg = ctx->profile->mac_cmd_reg;
    uint8_t total_len;
    size_t plen;
    uint32_t raw;
    bq28z_status_t st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                                &reg, 1u, blk, 36u);
    if (st != BQ28Z_OK) { return st; }
    if (blk[0] != 0x54u || blk[1] != 0x00u) {
        return BQ28Z_ERR_VERIFY_MISMATCH;
    }
    total_len = blk[35];
    if (total_len < 6u || total_len > 36u) {
        return BQ28Z_ERR_CHECKSUM;
    }
    plen = (size_t)(total_len - 4u);
    if (sec_mac_csum(blk, 2u + plen) != blk[34]) {
        return BQ28Z_ERR_CHECKSUM;
    }
    raw = (uint32_t)blk[2] | ((uint32_t)blk[3] << 8u);
    if (plen >= 4u) {
        raw |= ((uint32_t)blk[4] << 16u) | ((uint32_t)blk[5] << 24u);
    }
    *out = (bq28z_sec_state_t)((raw >> ctx->profile->op_status_sec_shift) & 0x03u);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_sec_step_internal(bq28z_ctx_t *ctx, uint32_t now) {
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!bq28z_time_reached(now, ctx->deadline_ms)) {
        return BQ28Z_IN_PROGRESS;
    }

    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_SEC_SEAL) {
        switch (ctx->async_step) {
            case 0u:
                if ((st = bq28z_mac_cmd_internal(ctx, ctx->profile->seal_cmd)) != BQ28Z_OK) { return st; }
                ctx->deadline_ms = now + 20u;
                ctx->async_step = 1u;
                return BQ28Z_IN_PROGRESS;
            case 1u:
                if ((st = bq28z_mac_cmd_internal(ctx, 0x0054u)) != BQ28Z_OK) { return st; }
                ctx->deadline_ms = now + 2u;
                ctx->async_step = 2u;
                return BQ28Z_IN_PROGRESS;
            case 2u:
                if ((st = read_sec_state_direct(ctx, &sec)) != BQ28Z_OK) { return st; }
                if (sec == BQ28Z_SEC_SEALED) { return BQ28Z_OK; }
                if (ctx->profile->seal_cmd_fallback == 0u ||
                    ctx->profile->seal_cmd_fallback == ctx->profile->seal_cmd) {
                    return BQ28Z_ERR_SECURITY;
                }
                if ((st = bq28z_mac_cmd_internal(ctx, ctx->profile->seal_cmd_fallback)) != BQ28Z_OK) { return st; }
                ctx->deadline_ms = now + 20u;
                ctx->async_step = 3u;
                return BQ28Z_IN_PROGRESS;
            case 3u:
                if ((st = bq28z_mac_cmd_internal(ctx, 0x0054u)) != BQ28Z_OK) { return st; }
                ctx->deadline_ms = now + 2u;
                ctx->async_step = 4u;
                return BQ28Z_IN_PROGRESS;
            default:
                if ((st = read_sec_state_direct(ctx, &sec)) != BQ28Z_OK) { return st; }
                return (sec == BQ28Z_SEC_SEALED) ? BQ28Z_OK : BQ28Z_ERR_SECURITY;
        }
    }

    /* Non-blocking two-stage UNSEAL / FULL_ACCESS state machine */
    switch (ctx->async_step) {
        case 0u:
            if ((st = bq28z_mac_cmd_internal(ctx, 0x0054u)) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 2u;
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        case 1u:
            if ((st = read_sec_state_direct(ctx, &sec)) != BQ28Z_OK) { return st; }
            if (ctx->mode.sec.target_stage == 1u) {
                if (sec == BQ28Z_SEC_UNSEALED || sec == BQ28Z_SEC_FULL_ACCESS) { return BQ28Z_OK; }
                ctx->async_step = 2u;
            } else if (ctx->mode.sec.target_stage == 2u) {
                if (sec == BQ28Z_SEC_FULL_ACCESS) { return BQ28Z_OK; }
                if (sec != BQ28Z_SEC_UNSEALED) { return BQ28Z_ERR_SECURITY; }
                ctx->async_step = 6u;
            } else {
                if (sec == BQ28Z_SEC_FULL_ACCESS) { return BQ28Z_OK; }
                ctx->async_step = (sec == BQ28Z_SEC_UNSEALED) ? 6u : 2u;
            }
            return BQ28Z_IN_PROGRESS;
        case 2u: /* Send Unseal Word 1 */
            ctx->mode.sec.word1_tick_ms = now;
            if ((st = bq28z_mac_cmd_internal(ctx, (uint16_t)(ctx->mode.sec.key_unseal & 0xFFFFu))) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 5u;
            ctx->async_step = 3u;
            return BQ28Z_IN_PROGRESS;
        case 3u: /* Send Unseal Word 2 within <4000 ms */
            if ((now - ctx->mode.sec.word1_tick_ms) >= ctx->profile->unseal_inter_word_max_ms) {
                record_sec_fail(ctx, now);
                return BQ28Z_ERR_TIMING;
            }
            if ((st = bq28z_mac_cmd_internal(ctx, (uint16_t)(ctx->mode.sec.key_unseal >> 16u))) != BQ28Z_OK) { record_sec_fail(ctx, now); return st; }
            ctx->deadline_ms = now + 10u;
            ctx->async_step = 4u;
            return BQ28Z_IN_PROGRESS;
        case 4u:
            if ((st = bq28z_mac_cmd_internal(ctx, 0x0054u)) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 2u;
            ctx->async_step = 5u;
            return BQ28Z_IN_PROGRESS;
        case 5u:
            if ((st = read_sec_state_direct(ctx, &sec)) != BQ28Z_OK) { return st; }
            if (sec != BQ28Z_SEC_UNSEALED && sec != BQ28Z_SEC_FULL_ACCESS) {
                record_sec_fail(ctx, now);
                return BQ28Z_ERR_SECURITY;
            }
            ctx->has_sec_fail = false;
            if (ctx->mode.sec.target_stage == 1u || sec == BQ28Z_SEC_FULL_ACCESS) { return BQ28Z_OK; }
            ctx->async_step = 6u;
            return BQ28Z_IN_PROGRESS;
        case 6u: /* Send Full Access Word 1 */
            ctx->mode.sec.word1_tick_ms = now;
            if ((st = bq28z_mac_cmd_internal(ctx, (uint16_t)(ctx->mode.sec.key_fa & 0xFFFFu))) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 5u;
            ctx->async_step = 7u;
            return BQ28Z_IN_PROGRESS;
        case 7u: /* Send Full Access Word 2 within <4000 ms */
            if ((now - ctx->mode.sec.word1_tick_ms) >= ctx->profile->unseal_inter_word_max_ms) {
                record_sec_fail(ctx, now);
                return BQ28Z_ERR_TIMING;
            }
            if ((st = bq28z_mac_cmd_internal(ctx, (uint16_t)(ctx->mode.sec.key_fa >> 16u))) != BQ28Z_OK) { record_sec_fail(ctx, now); return st; }
            ctx->deadline_ms = now + 10u;
            ctx->async_step = 8u;
            return BQ28Z_IN_PROGRESS;
        case 8u:
            if ((st = bq28z_mac_cmd_internal(ctx, 0x0054u)) != BQ28Z_OK) { return st; }
            ctx->deadline_ms = now + 2u;
            ctx->async_step = 9u;
            return BQ28Z_IN_PROGRESS;
        default:
            if ((st = read_sec_state_direct(ctx, &sec)) != BQ28Z_OK) { return st; }
            if (sec != BQ28Z_SEC_FULL_ACCESS) {
                record_sec_fail(ctx, now);
                return BQ28Z_ERR_SECURITY;
            }
            ctx->has_sec_fail = false;
            return BQ28Z_OK;
    }
}

bq28z_status_t bq28z_sec_unseal(bq28z_ctx_t *ctx, uint32_t unseal_key) {
    bq28z_status_t st = bq28z_sec_unlock_start(ctx, unseal_key, 0u, 1u);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_sec_full_access(bq28z_ctx_t *ctx, uint32_t full_access_key) {
    bq28z_status_t st = bq28z_sec_unlock_start(ctx, 0u, full_access_key, 2u);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_sec_unlock_full(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                     uint32_t full_access_key) {
    bq28z_status_t st = bq28z_sec_unlock_start(ctx, unseal_key, full_access_key, 3u);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_sec_seal(bq28z_ctx_t *ctx) {
    bq28z_status_t st = bq28z_sec_seal_start(ctx);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_sec_reset(bq28z_ctx_t *ctx) {
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    st = bq28z_mac_cmd(ctx, ctx->profile->reset_cmd);
    if (st != BQ28Z_OK) { return st; }
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_WAIT_DELAY;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx) + 250u;
    return bq28z_poll_until_done_internal(ctx);
}

bq28z_status_t bq28z_sec_pf_clear(bq28z_ctx_t *ctx) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    return bq28z_mac_cmd(ctx, ctx->profile->pf_clear_cmd);
}

bq28z_status_t bq28z_sec_fet_control(bq28z_ctx_t *ctx) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    return bq28z_mac_cmd(ctx, ctx->profile->fet_control_cmd);
}

bq28z_status_t bq28z_sec_gauge_en(bq28z_ctx_t *ctx) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    return bq28z_mac_cmd(ctx, ctx->profile->gauge_en_cmd);
}
#endif
