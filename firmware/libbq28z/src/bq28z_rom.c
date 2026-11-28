#include "bq28z.h"
#include <string.h>

static bq28z_status_t rom_write_word(bq28z_ctx_t *ctx, uint8_t opcode, uint16_t word_le) {
    uint8_t tx[3];
    tx[0] = opcode;
    tx[1] = (uint8_t)(word_le & 0xFFu);
    tx[2] = (uint8_t)((word_le >> 8u) & 0xFFu);
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, tx, sizeof(tx));
}

static bq28z_status_t rom_ctrl_write(bq28z_ctx_t *ctx, uint16_t reg, uint16_t val) {
    bq28z_status_t st = rom_write_word(ctx, ctx->profile->rom_op_ctrl_sel, reg);
    if (st != BQ28Z_OK) {
        return st;
    }
    return rom_write_word(ctx, ctx->profile->rom_op_ctrl_val, val);
}

static bq28z_status_t rom_unlock_bank(bq28z_ctx_t *ctx, uint16_t bank_val) {
    bq28z_status_t st = rom_ctrl_write(ctx, 0x0000u, 0x00CCu);
    if (st != BQ28Z_OK) {
        return st;
    }
    return rom_ctrl_write(ctx, 0x0002u, bank_val);
}

static bool power_check(bq28z_ctx_t *ctx) {
    if (ctx->hal.power_is_safe) {
        return ctx->hal.power_is_safe(ctx->hal.user_ctx);
    }
    return true;
}

static bool is_all_ff(const uint8_t *buf, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (buf[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

bq28z_status_t bq28z_rom_probe(bq28z_ctx_t *ctx, bool *in_rom_out) {
    uint8_t op;
    uint8_t rx[2];
    bq28z_status_t st;

    if (!ctx || !in_rom_out) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    op = ctx->profile->rom_op_read_ver;
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                 &op, 1u, rx, sizeof(rx));
    *in_rom_out = (st == BQ28Z_OK);
    if (*in_rom_out && ctx->rom_state == BQ28Z_ROM_STATE_IDLE) {
        ctx->rom_state = BQ28Z_ROM_STATE_IN_ROM;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_enter(bq28z_ctx_t *ctx) {
    bool in_rom = false;
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (!power_check(ctx)) {
        return BQ28Z_ERR_POWER_UNSAFE;
    }

    (void)bq28z_rom_probe(ctx, &in_rom);
    if (in_rom) {
        if (ctx->rom_state == BQ28Z_ROM_STATE_IDLE) {
            ctx->rom_state = BQ28Z_ROM_STATE_IN_ROM;
        }
        return BQ28Z_OK;
    }

    st = bq28z_info_read_op_status(ctx, NULL, &sec);
    if (st != BQ28Z_OK) {
        return st;
    }
    if (sec != BQ28Z_SEC_FULL_ACCESS) {
        return BQ28Z_ERR_SECURITY;
    }

    /* Release PRES during flash/ROM transitions to prevent wake glitches */
    if (ctx->hal.pres_set) {
        ctx->hal.pres_set(ctx->hal.user_ctx, false);
    }

    st = bq28z_mac_cmd(ctx, ctx->profile->enter_rom_cmd);
    if (st != BQ28Z_OK) {
        return st;
    }
    ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_enter_delay_ms);

    (void)bq28z_rom_probe(ctx, &in_rom);
    if (!in_rom && ctx->profile->enter_rom_legacy_cmd != 0u) {
        st = bq28z_mac_cmd(ctx, ctx->profile->enter_rom_legacy_cmd);
        if (st == BQ28Z_OK) {
            ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_enter_delay_ms);
            (void)bq28z_rom_probe(ctx, &in_rom);
        }
    }
    if (!in_rom) {
        return BQ28Z_ERR_STATE;
    }
    ctx->rom_state = BQ28Z_ROM_STATE_IN_ROM;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_dump(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                              uint32_t offset, uint32_t len,
                              bq28z_rom_chunk_cb_t cb, void *user_ctx) {
    const bq28z_rom_region_desc_t *rdesc;
    uint32_t pos = 0u;
    uint8_t row_sz;
    uint8_t read_op;
    uint16_t bank_val;
    bq28z_status_t st;

    if (!ctx || !cb) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    rdesc = bq28z_profile_get_rom_region(ctx->profile, region);
    if (!rdesc || offset >= rdesc->size_bytes) {
        return BQ28Z_ERR_OUT_OF_RANGE;
    }
    if (len == 0u || (offset + len) > rdesc->size_bytes) {
        len = rdesc->size_bytes - offset;
    }

    st = bq28z_rom_enter(ctx);
    if (st != BQ28Z_OK) {
        return st;
    }

    row_sz = ctx->profile->rom_row_size;
    bank_val = (region == BQ28Z_ROM_REGION_IFIB) ? 0x00B8u : 0x0000u;
    read_op = (region == BQ28Z_ROM_REGION_DF) ? ctx->profile->rom_op_read_df_row
                                              : ctx->profile->rom_op_read_if_row;

    st = rom_unlock_bank(ctx, bank_val);
    if (st != BQ28Z_OK) {
        return st;
    }

    while (pos < len) {
        uint8_t rx[1 + BQ28Z_ROM_ROW_MAX];
        uint32_t chunk = len - pos;
        uint16_t rom_off = (uint16_t)(rdesc->rom_base_offset + offset + pos);
        if (chunk > row_sz) {
            chunk = row_sz;
        }

        st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, rom_off);
        if (st != BQ28Z_OK) {
            return st;
        }
        /* SMBus Block Read returns [byte_count, data[0..row_sz-1]] */
        st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                     &read_op, 1u, rx, (size_t)(1u + row_sz));
        if (st != BQ28Z_OK) {
            return st;
        }
        if (rx[0] < chunk || rx[0] > BQ28Z_ROM_ROW_MAX) {
            return BQ28Z_ERR_VERIFY_MISMATCH;
        }

        st = cb(region, rdesc->start_addr + offset + pos, &rx[1], chunk, user_ctx);
        if (st != BQ28Z_OK) {
            return st;
        }
        pos += chunk;
    }

    if (region == BQ28Z_ROM_REGION_IFIB) {
        (void)rom_unlock_bank(ctx, 0x0000u);
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_flash_begin(bq28z_ctx_t *ctx, bool erase_df, bool erase_if) {
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (!power_check(ctx)) {
        return BQ28Z_ERR_POWER_UNSAFE;
    }

    st = bq28z_rom_enter(ctx);
    if (st != BQ28Z_OK) {
        return st;
    }

    ctx->rom_regions_written_mask = 0u;
    ctx->rom_bytes_written = 0u;
    ctx->rom_ifib_sig_pending = false;
    ctx->rom_ifib_sig[0] = (uint8_t)(ctx->profile->rom_valid_fw_magic & 0xFFu);
    ctx->rom_ifib_sig[1] = (uint8_t)((ctx->profile->rom_valid_fw_magic >> 8u) & 0xFFu);

    st = rom_unlock_bank(ctx, 0x0000u);
    if (st != BQ28Z_OK) {
        ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
        return st;
    }

    if (erase_if) {
        const uint16_t hdr_rows[2] = { 0x0000u, 0x0080u };
        for (size_t i = 0u; i < 2u; ++i) {
            if (!power_check(ctx)) {
                ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
                return BQ28Z_ERR_POWER_UNSAFE;
            }
            if ((st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, hdr_rows[i])) != BQ28Z_OK ||
                (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK ||
                (st = rom_write_word(ctx, ctx->profile->rom_op_erase_row, hdr_rows[i])) != BQ28Z_OK) {
                ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
                return st;
            }
            ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_page_erase_delay_ms);
        }

        /* Erase IFIB bank row 0x0180 */
        if (!power_check(ctx)) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return BQ28Z_ERR_POWER_UNSAFE;
        }
        if ((st = rom_unlock_bank(ctx, 0x00B8u)) != BQ28Z_OK ||
            (st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, 0x0180u)) != BQ28Z_OK ||
            (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK ||
            (st = rom_write_word(ctx, ctx->profile->rom_op_erase_row, 0x0180u)) != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_page_erase_delay_ms);

        st = rom_unlock_bank(ctx, 0x0000u);
        if (st != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
    }

    if (erase_df) {
        if (!power_check(ctx)) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return BQ28Z_ERR_POWER_UNSAFE;
        }
        st = rom_write_word(ctx, ctx->profile->rom_op_mass_erase_df, ctx->profile->rom_unlock_key);
        if (st != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_df_mass_erase_delay_ms);
    }

    if (erase_if) {
        if (!power_check(ctx)) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return BQ28Z_ERR_POWER_UNSAFE;
        }
        st = rom_write_word(ctx, ctx->profile->rom_op_mass_erase_if, ctx->profile->rom_unlock_key);
        if (st != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_if_mass_erase_delay_ms);
    }

    ctx->rom_state = BQ28Z_ROM_STATE_ERASED;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_flash_write(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                     uint32_t addr, const uint8_t *data, size_t len) {
    const bq28z_rom_region_desc_t *rdesc;
    size_t pos = 0u;
    uint8_t row_sz;
    bq28z_status_t st;

    if (!ctx || !data || len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (ctx->rom_state != BQ28Z_ROM_STATE_ERASED &&
        ctx->rom_state != BQ28Z_ROM_STATE_WRITING) {
        return BQ28Z_ERR_STATE;
    }
    rdesc = bq28z_profile_get_rom_region(ctx->profile, region);
    if (!rdesc || addr < rdesc->start_addr ||
        (addr + (uint32_t)len) > (rdesc->start_addr + rdesc->size_bytes)) {
        return BQ28Z_ERR_OUT_OF_RANGE;
    }

    row_sz = ctx->profile->rom_row_size;
    st = rom_unlock_bank(ctx, (region == BQ28Z_ROM_REGION_IFIB) ? 0x00B8u : 0x0000u);
    if (st != BQ28Z_OK) {
        ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
        return st;
    }

    while (pos < len) {
        uint8_t tx[4 + BQ28Z_ROM_ROW_MAX];
        uint8_t row_buf[BQ28Z_ROM_ROW_MAX];
        size_t chunk = len - pos;
        uint32_t cur_addr = addr + (uint32_t)pos;
        uint16_t rom_off = (uint16_t)(rdesc->rom_base_offset + (cur_addr - rdesc->start_addr));

        if (chunk > row_sz) {
            chunk = row_sz;
        }
        if (!power_check(ctx)) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return BQ28Z_ERR_POWER_UNSAFE;
        }

        memcpy(row_buf, &data[pos], chunk);

        /* Hold back IFIB valid-FW signature (offset 0x0000..0x0001) until flash_end */
        if (region == BQ28Z_ROM_REGION_IFIB && rom_off == 0x0000u && chunk >= 2u) {
            ctx->rom_ifib_sig[0] = row_buf[0];
            ctx->rom_ifib_sig[1] = row_buf[1];
            ctx->rom_ifib_sig_pending = true;
            row_buf[0] = 0xFFu;
            row_buf[1] = 0xFFu;
        }

        if (region == BQ28Z_ROM_REGION_DF && is_all_ff(row_buf, chunk)) {
            pos += chunk;
            continue;
        }

        if (region == BQ28Z_ROM_REGION_IFIB) {
            if ((st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, rom_off)) != BQ28Z_OK ||
                (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK) {
                ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
                return st;
            }
        }

        /* SMBus Block Write: [opcode, byte_count(chunk+2), off_lo, off_hi, data...] */
        tx[0] = (region == BQ28Z_ROM_REGION_DF) ? ctx->profile->rom_op_write_df_row
                                                : ctx->profile->rom_op_write_if_row;
        tx[1] = (uint8_t)(chunk + 2u);
        tx[2] = (uint8_t)(rom_off & 0xFFu);
        tx[3] = (uint8_t)((rom_off >> 8u) & 0xFFu);
        memcpy(&tx[4], row_buf, chunk);

        st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                tx, 4u + chunk);
        if (st != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }

        if (region == BQ28Z_ROM_REGION_DF) {
            ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_df_row_write_delay_ms);
        } else if (region == BQ28Z_ROM_REGION_IF) {
            ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_if_row_write_delay_ms);
        } else {
            ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_ifib_row_write_delay_ms);
        }

        ctx->rom_bytes_written += (uint32_t)chunk;
        pos += chunk;
    }

    ctx->rom_regions_written_mask |= (uint8_t)(1u << (uint8_t)region);
    ctx->rom_state = BQ28Z_ROM_STATE_WRITING;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_flash_end(bq28z_ctx_t *ctx, bool exit_to_fw) {
    uint8_t sig_tx[6];
    uint8_t exit_tx[2];
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    /* Refuse unsafe ROM exit if flash was aborted, failed, or empty */
    if (ctx->rom_state != BQ28Z_ROM_STATE_WRITING || ctx->rom_bytes_written == 0u) {
        return BQ28Z_ERR_STATE;
    }
    if (!power_check(ctx)) {
        ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
        return BQ28Z_ERR_POWER_UNSAFE;
    }

    if (ctx->rom_ifib_sig_pending) {
        if ((st = rom_unlock_bank(ctx, 0x00B8u)) != BQ28Z_OK ||
            (st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, 0x0000u)) != BQ28Z_OK ||
            (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
        sig_tx[0] = ctx->profile->rom_op_write_if_row;
        sig_tx[1] = 0x04u;
        sig_tx[2] = 0x00u;
        sig_tx[3] = 0x00u;
        sig_tx[4] = ctx->rom_ifib_sig[0];
        sig_tx[5] = ctx->rom_ifib_sig[1];
        st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                sig_tx, sizeof(sig_tx));
        if (st != BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_ifib_row_write_delay_ms);
        ctx->rom_ifib_sig_pending = false;
    }

    st = rom_unlock_bank(ctx, 0x0000u);
    if (st != BQ28Z_OK) {
        ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
        return st;
    }

    if (exit_to_fw) {
        ctx->hal.delay_ms(ctx->hal.user_ctx, 200u);
        exit_tx[0] = ctx->profile->rom_op_exit;
        exit_tx[1] = 0x11u;
        st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                exit_tx, sizeof(exit_tx));
        if (st != BQ28Z_OK) {
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_exit_delay_ms);
        ctx->rom_state = BQ28Z_ROM_STATE_IDLE;
    } else {
        ctx->rom_state = BQ28Z_ROM_STATE_IN_ROM;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_abort(bq28z_ctx_t *ctx) {
    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    /* Deliberately stay in ROM mode without committing valid-FW magic */
    ctx->rom_state = BQ28Z_ROM_STATE_FAILED;
    ctx->rom_ifib_sig_pending = false;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_recover(bq28z_ctx_t *ctx, bool attempt_exit_fw) {
    bool in_rom = false;
    uint16_t v = 0u;
    bq28z_status_t st;

    if (!ctx) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (ctx->hal.i2c_bus_recover) {
        (void)ctx->hal.i2c_bus_recover(ctx->hal.user_ctx);
    }

    (void)bq28z_rom_probe(ctx, &in_rom);
    if (!in_rom) {
        st = bq28z_read_std_u16(ctx, 0x08u, &v);
        if (st == BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_IDLE;
            return BQ28Z_OK;
        }
        return BQ28Z_ERR_I2C_NACK;
    }

    if (attempt_exit_fw) {
        uint8_t exit_tx[2];
        if (!power_check(ctx)) {
            return BQ28Z_ERR_POWER_UNSAFE;
        }
        exit_tx[0] = ctx->profile->rom_op_exit;
        exit_tx[1] = 0x11u;
        st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                exit_tx, sizeof(exit_tx));
        if (st != BQ28Z_OK) {
            return st;
        }
        ctx->hal.delay_ms(ctx->hal.user_ctx, ctx->profile->rom_exit_delay_ms);
        st = bq28z_read_std_u16(ctx, 0x08u, &v);
        if (st == BQ28Z_OK) {
            ctx->rom_state = BQ28Z_ROM_STATE_IDLE;
            return BQ28Z_OK;
        }
    }
    ctx->rom_state = BQ28Z_ROM_STATE_IN_ROM;
    return BQ28Z_OK;
}
