#include "bq28z.h"

static bq28z_status_t check_cooldown(bq28z_ctx_t *ctx) {
    if (!ctx->has_sec_fail) {
        return BQ28Z_OK;
    }
    uint32_t now = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    uint32_t elapsed = now - ctx->last_sec_fail_tick_ms;
    if (elapsed < ctx->profile->unseal_fail_cooldown_ms) {
        return BQ28Z_ERR_COOLDOWN;
    }
    ctx->has_sec_fail = false;
    return BQ28Z_OK;
}

static void record_sec_fail(bq28z_ctx_t *ctx) {
    ctx->last_sec_fail_tick_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    ctx->has_sec_fail = true;
}

static bq28z_status_t send_two_word_key(bq28z_ctx_t *ctx, uint32_t key32,
                                        bq28z_sec_state_t expected_state) {
    uint16_t word1 = (uint16_t)(key32 & 0xFFFFu);
    uint16_t word2 = (uint16_t)((key32 >> 16u) & 0xFFFFu);
    uint32_t t0;
    uint32_t t1;
    bq28z_sec_state_t actual = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    st = check_cooldown(ctx);
    if (st != BQ28Z_OK) {
        return st;
    }

    t0 = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    st = bq28z_mac_cmd(ctx, word1);
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, 5u);

    t1 = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    /* Gauge rejects key if 2nd word arrives >= 4000 ms after 1st */
    if ((t1 - t0) >= ctx->profile->unseal_inter_word_max_ms) {
        record_sec_fail(ctx);
        return BQ28Z_ERR_TIMING;
    }

    st = bq28z_mac_cmd(ctx, word2);
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, 10u);

    st = bq28z_info_read_op_status(ctx, NULL, &actual);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (actual != expected_state &&
        !(expected_state == BQ28Z_SEC_UNSEALED && actual == BQ28Z_SEC_FULL_ACCESS)) {
        record_sec_fail(ctx);
        return BQ28Z_ERR_SECURITY;
    }
    ctx->has_sec_fail = false;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_sec_unseal(bq28z_ctx_t *ctx, uint32_t unseal_key) {
    bq28z_sec_state_t cur = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = bq28z_info_read_op_status(ctx, NULL, &cur);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (cur == BQ28Z_SEC_UNSEALED || cur == BQ28Z_SEC_FULL_ACCESS) {
        return BQ28Z_OK;
    }
    return send_two_word_key(ctx, unseal_key, BQ28Z_SEC_UNSEALED);
}

bq28z_status_t bq28z_sec_full_access(bq28z_ctx_t *ctx, uint32_t full_access_key) {
    bq28z_sec_state_t cur = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = bq28z_info_read_op_status(ctx, NULL, &cur);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (cur == BQ28Z_SEC_FULL_ACCESS) {
        return BQ28Z_OK;
    }
    if (cur != BQ28Z_SEC_UNSEALED) {
        return BQ28Z_ERR_SECURITY;
    }
    return send_two_word_key(ctx, full_access_key, BQ28Z_SEC_FULL_ACCESS);
}

bq28z_status_t bq28z_sec_unlock_full(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                     uint32_t full_access_key) {
    bq28z_status_t st = bq28z_sec_unseal(ctx, unseal_key);
    if (st != BQ28Z_OK) {
        return st;
    }
    return bq28z_sec_full_access(ctx, full_access_key);
}

bq28z_status_t bq28z_sec_seal(bq28z_ctx_t *ctx) {
    bq28z_sec_state_t cur = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = bq28z_mac_cmd(ctx, ctx->profile->seal_cmd);
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, 20u);

    st = bq28z_info_read_op_status(ctx, NULL, &cur);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (cur == BQ28Z_SEC_SEALED) {
        return BQ28Z_OK;
    }

    if (ctx->profile->seal_cmd_fallback != 0u &&
        ctx->profile->seal_cmd_fallback != ctx->profile->seal_cmd) {
        st = bq28z_mac_cmd(ctx, ctx->profile->seal_cmd_fallback);
        if (st != BQ28Z_OK) {
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, 20u);
        st = bq28z_info_read_op_status(ctx, NULL, &cur);
        if (st != BQ28Z_OK) {
            return st;
        }
        if (cur == BQ28Z_SEC_SEALED) {
            return BQ28Z_OK;
        }
    }
    return BQ28Z_ERR_SECURITY;
}

bq28z_status_t bq28z_sec_reset(bq28z_ctx_t *ctx) {
    bq28z_status_t st;
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = bq28z_mac_cmd(ctx, ctx->profile->reset_cmd);
    if (st == BQ28Z_OK) {
        ctx->hal.delay_ms(ctx->hal.user_ctx, 250u);
    }
    return st;
}

bq28z_status_t bq28z_sec_pf_clear(bq28z_ctx_t *ctx) {
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    return bq28z_mac_cmd(ctx, ctx->profile->pf_clear_cmd);
}

bq28z_status_t bq28z_sec_fet_control(bq28z_ctx_t *ctx) {
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    return bq28z_mac_cmd(ctx, ctx->profile->fet_control_cmd);
}

bq28z_status_t bq28z_sec_gauge_en(bq28z_ctx_t *ctx) {
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    return bq28z_mac_cmd(ctx, ctx->profile->gauge_en_cmd);
}
