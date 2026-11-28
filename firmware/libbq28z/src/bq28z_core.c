#include "bq28z.h"
#include <string.h>

static uint8_t bq28z_calc_mac_checksum(const uint8_t *buf, size_t len) {
    uint8_t sum = 0u;
    for (size_t i = 0u; i < len; ++i) {
        sum = (uint8_t)(sum + buf[i]);
    }
    return (uint8_t)(0xFFu - sum);
}

bq28z_status_t bq28z_init(bq28z_ctx_t *ctx, const bq28z_hal_t *hal,
                          const bq28z_chip_profile_t *profile) {
    if (!ctx || !hal || !hal->i2c_write || !hal->i2c_read ||
        !hal->i2c_write_read || !hal->delay_ms || !hal->get_tick_ms) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->hal = *hal;
    ctx->profile = profile ? profile : bq28z_profile_bq28z610_v017();
    ctx->rom_state = BQ28Z_ROM_STATE_IDLE;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_bus_recover(bq28z_ctx_t *ctx) {
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (!ctx->hal.i2c_bus_recover) {
        return BQ28Z_ERR_UNSUPPORTED;
    }
    return ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
}

bq28z_status_t bq28z_read_std_u16(bq28z_ctx_t *ctx, uint8_t reg, uint16_t *out) {
    uint8_t rx[2];
    bq28z_status_t st;
    if (!ctx || !out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                 &reg, 1u, rx, 2u);
    if (st == BQ28Z_ERR_I2C_BUS && ctx->hal.i2c_bus_recover) {
        (void)ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
        st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                     &reg, 1u, rx, 2u);
    }
    if (st != BQ28Z_OK) {
        return st;
    }
    *out = (uint16_t)((uint16_t)rx[0] | ((uint16_t)rx[1] << 8u));
    return BQ28Z_OK;
}

bq28z_status_t bq28z_mac_cmd(bq28z_ctx_t *ctx, uint16_t subcmd) {
    uint8_t tx[3];
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    tx[0] = ctx->profile->mac_cmd_reg;
    tx[1] = (uint8_t)(subcmd & 0xFFu);
    tx[2] = (uint8_t)((subcmd >> 8u) & 0xFFu);
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                              tx, sizeof(tx));
}

bq28z_status_t bq28z_mac_read(bq28z_ctx_t *ctx, uint16_t subcmd,
                              uint8_t *out, size_t max_len, size_t *out_len) {
    uint8_t reg;
    uint8_t blk[36]; /* 0x3E..0x61: 2B cmd + 32B data + 1B csum + 1B len */
    uint8_t total_len;
    size_t payload_len;
    uint8_t calc_csum;
    bq28z_status_t st;

    if (!ctx || !out || max_len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }

    st = bq28z_mac_cmd(ctx, subcmd);
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, 2u);

    reg = ctx->profile->mac_cmd_reg;
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                                 &reg, 1u, blk, sizeof(blk));
    if (st != BQ28Z_OK) {
        return st;
    }

    if (blk[0] != (uint8_t)(subcmd & 0xFFu) ||
        blk[1] != (uint8_t)((subcmd >> 8u) & 0xFFu)) {
        return BQ28Z_ERR_VERIFY_MISMATCH;
    }

    total_len = blk[35];
    if (total_len < 4u || total_len > 36u) {
        return BQ28Z_ERR_CHECKSUM;
    }
    payload_len = (size_t)(total_len - 4u);
    calc_csum = bq28z_calc_mac_checksum(blk, 2u + payload_len);
    if (calc_csum != blk[34]) {
        return BQ28Z_ERR_CHECKSUM;
    }

    if (payload_len > max_len) {
        payload_len = max_len;
    }
    if (payload_len > 0u) {
        memcpy(out, &blk[2], payload_len);
    }
    if (out_len) {
        *out_len = payload_len;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_mac_write(bq28z_ctx_t *ctx, uint16_t subcmd,
                               const uint8_t *data, size_t len) {
    uint8_t tx[3 + BQ28Z_MAC_BLOCK_MAX];
    uint8_t meta[3];
    bq28z_status_t st;

    if (!ctx || (!data && len > 0u) || len > BQ28Z_MAC_BLOCK_MAX) {
        return BQ28Z_ERR_INVALID_ARG;
    }

    tx[0] = ctx->profile->mac_cmd_reg;
    tx[1] = (uint8_t)(subcmd & 0xFFu);
    tx[2] = (uint8_t)((subcmd >> 8u) & 0xFFu);
    if (len > 0u) {
        memcpy(&tx[3], data, len);
    }

    st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                              tx, 3u + len);
    if (st != BQ28Z_OK) {
        return st;
    }

    /* 0x60 = ~(sum(addr_lo, addr_hi, data...)), 0x61 = len + 4 */
    meta[0] = ctx->profile->mac_checksum_reg;
    meta[1] = bq28z_calc_mac_checksum(&tx[1], 2u + len);
    meta[2] = (uint8_t)(len + 4u);
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->normal_addr7,
                              meta, sizeof(meta));
}
