#include "bq28z.h"
#include <string.h>

static bool df_range_valid(const bq28z_chip_profile_t *p, uint16_t addr, size_t len) {
    uint32_t start = p->df_region.start_addr;
    uint32_t end = start + p->df_region.size_bytes;
    return len > 0u && (uint32_t)addr >= start && ((uint32_t)addr + (uint32_t)len) <= end;
}

bq28z_status_t bq28z_df_read(bq28z_ctx_t *ctx, uint16_t addr,
                             uint8_t *out, size_t len) {
    size_t off = 0u;
    if (!ctx || !out || !df_range_valid(ctx->profile, addr, len)) {
        return BQ28Z_ERR_INVALID_ARG;
    }

    while (off < len) {
        uint8_t blk[BQ28Z_MAC_BLOCK_MAX];
        size_t got = 0u;
        size_t chunk = len - off;
        bq28z_status_t st;

        if (chunk > BQ28Z_MAC_BLOCK_MAX) {
            chunk = BQ28Z_MAC_BLOCK_MAX;
        }
        st = bq28z_mac_read(ctx, (uint16_t)(addr + off), blk, sizeof(blk), &got);
        if (st != BQ28Z_OK) {
            return st;
        }
        if (got < chunk) {
            return BQ28Z_ERR_VERIFY_MISMATCH;
        }
        memcpy(&out[off], blk, chunk);
        off += chunk;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_df_write(bq28z_ctx_t *ctx, uint16_t addr,
                              const uint8_t *data, size_t len) {
    size_t off = 0u;
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx || !data || !df_range_valid(ctx->profile, addr, len)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (ctx->hal.power_is_safe && !ctx->hal.power_is_safe(ctx->hal.user_ctx)) {
        return BQ28Z_ERR_POWER_UNSAFE;
    }

    st = bq28z_info_read_op_status(ctx, NULL, &sec);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (sec == BQ28Z_SEC_SEALED || sec == BQ28Z_SEC_RESERVED) {
        return BQ28Z_ERR_SECURITY;
    }

    while (off < len) {
        uint8_t verify[BQ28Z_MAC_BLOCK_MAX];
        size_t chunk = len - off;
        uint16_t cur_addr = (uint16_t)(addr + off);
        if (chunk > BQ28Z_MAC_BLOCK_MAX) {
            chunk = BQ28Z_MAC_BLOCK_MAX;
        }
        if (ctx->hal.power_is_safe && !ctx->hal.power_is_safe(ctx->hal.user_ctx)) {
            return BQ28Z_ERR_POWER_UNSAFE;
        }

        st = bq28z_mac_write(ctx, cur_addr, &data[off], chunk);
        if (st != BQ28Z_OK) {
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->df_commit_delay_ms);

        /* Mandatory read-back verification after flash commit */
        st = bq28z_df_read(ctx, cur_addr, verify, chunk);
        if (st != BQ28Z_OK) {
            return st;
        }
        if (memcmp(verify, &data[off], chunk) != 0) {
            return BQ28Z_ERR_VERIFY_MISMATCH;
        }
        off += chunk;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_df_get_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t *val_out) {
    const bq28z_df_param_desc_t *desc;
    uint8_t raw[4];
    bq28z_status_t st;

    if (!ctx || !val_out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    desc = bq28z_profile_get_df_param(ctx->profile, param_id);
    if (!desc || desc->size == 0u || desc->size > 4u) {
        return BQ28Z_ERR_UNSUPPORTED;
    }

    st = bq28z_df_read(ctx, desc->addr, raw, desc->size);
    if (st != BQ28Z_OK) {
        return st;
    }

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

bq28z_status_t bq28z_df_set_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t value) {
    const bq28z_df_param_desc_t *desc;
    uint8_t raw[4];

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    desc = bq28z_profile_get_df_param(ctx->profile, param_id);
    if (!desc || desc->size == 0u || desc->size > 4u) {
        return BQ28Z_ERR_UNSUPPORTED;
    }

    if (desc->size == 1u) {
        if ((!desc->is_signed && (value < 0 || value > 255)) ||
            (desc->is_signed && (value < -128 || value > 127))) {
            return BQ28Z_ERR_OUT_OF_RANGE;
        }
        raw[0] = (uint8_t)(value & 0xFF);
    } else if (desc->size == 2u) {
        if ((!desc->is_signed && (value < 0 || value > 65535)) ||
            (desc->is_signed && (value < -32768 || value > 32767))) {
            return BQ28Z_ERR_OUT_OF_RANGE;
        }
        raw[0] = (uint8_t)(value & 0xFF);
        raw[1] = (uint8_t)((value >> 8) & 0xFF);
    } else {
        uint32_t u = (uint32_t)value;
        raw[0] = (uint8_t)(u & 0xFFu);
        raw[1] = (uint8_t)((u >> 8u) & 0xFFu);
        raw[2] = (uint8_t)((u >> 16u) & 0xFFu);
        raw[3] = (uint8_t)((u >> 24u) & 0xFFu);
    }
    return bq28z_df_write(ctx, desc->addr, raw, desc->size);
}

bq28z_status_t bq28z_df_dump(bq28z_ctx_t *ctx, uint16_t start_addr, size_t len,
                             bq28z_rom_chunk_cb_t cb, void *user_ctx) {
    size_t off = 0u;
    if (!ctx || !cb || !df_range_valid(ctx->profile, start_addr, len)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    while (off < len) {
        uint8_t blk[BQ28Z_MAC_BLOCK_MAX];
        size_t chunk = len - off;
        bq28z_status_t st;
        if (chunk > BQ28Z_MAC_BLOCK_MAX) {
            chunk = BQ28Z_MAC_BLOCK_MAX;
        }
        st = bq28z_df_read(ctx, (uint16_t)(start_addr + off), blk, chunk);
        if (st != BQ28Z_OK) {
            return st;
        }
        st = cb(BQ28Z_ROM_REGION_DF, (uint32_t)(start_addr + off), blk, chunk, user_ctx);
        if (st != BQ28Z_OK) {
            return st;
        }
        off += chunk;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_df_restore(bq28z_ctx_t *ctx, uint16_t start_addr,
                                const uint8_t *image, size_t len) {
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
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (confirm_magic != BQ28Z_KEY_CONFIRM_MAGIC ||
        confirm_magic_repeat != BQ28Z_KEY_CONFIRM_MAGIC) {
        return BQ28Z_ERR_SECURITY;
    }
    if (ctx->hal.power_is_safe && !ctx->hal.power_is_safe(ctx->hal.user_ctx)) {
        return BQ28Z_ERR_POWER_UNSAFE;
    }

    st = bq28z_info_read_op_status(ctx, NULL, &sec);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (sec != BQ28Z_SEC_FULL_ACCESS) {
        return BQ28Z_ERR_SECURITY;
    }

    /* MAC 0x0035 payload: Unseal_W1, Unseal_W2, FA_W1, FA_W2 (little-endian) */
    payload[0] = (uint8_t)(new_unseal_key & 0xFFu);
    payload[1] = (uint8_t)((new_unseal_key >> 8u) & 0xFFu);
    payload[2] = (uint8_t)((new_unseal_key >> 16u) & 0xFFu);
    payload[3] = (uint8_t)((new_unseal_key >> 24u) & 0xFFu);
    payload[4] = (uint8_t)(new_full_access_key & 0xFFu);
    payload[5] = (uint8_t)((new_full_access_key >> 8u) & 0xFFu);
    payload[6] = (uint8_t)((new_full_access_key >> 16u) & 0xFFu);
    payload[7] = (uint8_t)((new_full_access_key >> 24u) & 0xFFu);

    st = bq28z_mac_write(ctx, ctx->profile->security_keys_cmd, payload, sizeof(payload));
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->df_commit_delay_ms);

    st = bq28z_mac_read(ctx, ctx->profile->security_keys_cmd, verify, sizeof(verify), &got);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (got < sizeof(payload) || memcmp(verify, payload, sizeof(payload)) != 0) {
        return BQ28Z_ERR_VERIFY_MISMATCH;
    }
    return BQ28Z_OK;
}
