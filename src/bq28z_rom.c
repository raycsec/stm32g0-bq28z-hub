#include "internal/bq28z_internal.h"
#include <string.h>

#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH

static bq28z_status_t rom_write_word(bq28z_ctx_t *ctx, uint8_t opcode, uint16_t word_le) {
    uint8_t tx[3] = { opcode, (uint8_t)(word_le & 0xFFu), (uint8_t)(word_le >> 8u) };
    return ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, tx, sizeof(tx));
}

static bq28z_status_t rom_unlock_bank(bq28z_ctx_t *ctx, uint16_t bank_val) {
    bq28z_status_t st;
    if ((st = rom_write_word(ctx, ctx->profile->rom_op_ctrl_sel, 0x0000u)) != BQ28Z_OK) { return st; }
    if ((st = rom_write_word(ctx, ctx->profile->rom_op_ctrl_val, 0x00CCu)) != BQ28Z_OK) { return st; }
    if ((st = rom_write_word(ctx, ctx->profile->rom_op_ctrl_sel, 0x0002u)) != BQ28Z_OK) { return st; }
    return rom_write_word(ctx, ctx->profile->rom_op_ctrl_val, bank_val);
}

static bq28z_status_t poll_wait_ms(bq28z_ctx_t *ctx, uint32_t ms) {
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_WAIT_DELAY;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx) + ms;
    return bq28z_poll_until_done_internal(ctx);
}

static bq28z_status_t rom_probe_internal(bq28z_ctx_t *ctx, bool *in_rom_out) {
    uint8_t op;
    uint8_t rx[2];
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx) || !in_rom_out) { return BQ28Z_ERR_INVALID_ARG; }
    op = ctx->profile->rom_op_read_ver;
    st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->rom_addr7, &op, 1u, rx, sizeof(rx));
    *in_rom_out = (st == BQ28Z_OK);
    if (*in_rom_out && ctx->rom_state == (uint8_t)BQ28Z_ROM_STATE_IDLE) {
        ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
    }
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_probe(bq28z_ctx_t *ctx, bool *in_rom_out) {
    if (!bq28z_ctx_is_valid(ctx) || !in_rom_out) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    return rom_probe_internal(ctx, in_rom_out);
}

static bq28z_status_t rom_enter_async_begin(bq28z_ctx_t *ctx,
                                            uint8_t *step_out,
                                            uint32_t *deadline_out) {
    bool in_rom = false;
    uint32_t ilock;
    uint32_t now = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    bq28z_status_t st;

    (void)rom_probe_internal(ctx, &in_rom);
    if (in_rom) {
        ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
        if (ilock != BQ28Z_ILOCK_NONE) { return bq28z_ilock_to_status(ilock); }
        if (ctx->rom_state == (uint8_t)BQ28Z_ROM_STATE_IDLE) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
        }
        *step_out = 0u;
        *deadline_out = now;
        return BQ28Z_OK;
    }
    if (ctx->hal.pres_set) { ctx->hal.pres_set(ctx->hal.user_ctx, false); }
    ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, true, NULL);
    if (ilock != BQ28Z_ILOCK_NONE) { return bq28z_ilock_to_status(ilock); }
    if ((st = bq28z_mac_cmd(ctx, ctx->profile->enter_rom_cmd)) != BQ28Z_OK) { return st; }
    *step_out = 0x80u;
    *deadline_out = ctx->hal.get_tick_ms(ctx->hal.user_ctx) + ctx->profile->rom_enter_delay_ms;
    return BQ28Z_OK;
}

static bq28z_status_t rom_enter_async_step(bq28z_ctx_t *ctx, uint32_t now) {
    bool in_rom = false;
    if (ctx->async_step == 0x80u) {
        uint32_t ilock;
        (void)rom_probe_internal(ctx, &in_rom);
        if (in_rom) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
            ctx->async_step = 0u;
            return BQ28Z_IN_PROGRESS;
        }
        ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
        if (ilock != BQ28Z_ILOCK_NONE) { return bq28z_ilock_to_status(ilock); }
        if (ctx->profile->enter_rom_legacy_cmd != 0u &&
            bq28z_mac_cmd_internal(ctx, ctx->profile->enter_rom_legacy_cmd) == BQ28Z_OK) {
            ctx->deadline_ms = now + ctx->profile->rom_enter_delay_ms;
            ctx->async_step = 0x81u;
            return BQ28Z_IN_PROGRESS;
        }
        return BQ28Z_ERR_STATE;
    }
    (void)rom_probe_internal(ctx, &in_rom);
    if (!in_rom) { return BQ28Z_ERR_STATE; }
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
    ctx->async_step = 0u;
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_rom_enter(bq28z_ctx_t *ctx) {
    bool in_rom = false;
    uint32_t ilock;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    (void)rom_probe_internal(ctx, &in_rom);
    if (in_rom) {
        /* Always verify hardware interlocks even when chip is already in ROM mode */
        ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
        if (ilock != BQ28Z_ILOCK_NONE) {
            if (ilock & BQ28Z_ILOCK_POWER_RAIL) { return BQ28Z_ERR_POWER_UNSAFE; }
            return BQ28Z_ERR_INTERLOCK;
        }
        if (ctx->rom_state == (uint8_t)BQ28Z_ROM_STATE_IDLE) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
        }
        return BQ28Z_OK;
    }
    if (ctx->hal.pres_set) { ctx->hal.pres_set(ctx->hal.user_ctx, false); }
    ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, true, NULL);
    if (ilock != BQ28Z_ILOCK_NONE) {
        if (ilock & BQ28Z_ILOCK_POWER_RAIL) { return BQ28Z_ERR_POWER_UNSAFE; }
        if (ilock & BQ28Z_ILOCK_SEC_INSUFFICIENT) { return BQ28Z_ERR_SECURITY; }
        return BQ28Z_ERR_INTERLOCK;
    }
    if ((st = bq28z_mac_cmd(ctx, ctx->profile->enter_rom_cmd)) != BQ28Z_OK) { return st; }
    if ((st = poll_wait_ms(ctx, ctx->profile->rom_enter_delay_ms)) != BQ28Z_OK) { return st; }

    (void)rom_probe_internal(ctx, &in_rom);
    if (!in_rom && ctx->profile->enter_rom_legacy_cmd != 0u) {
        if (bq28z_mac_cmd(ctx, ctx->profile->enter_rom_legacy_cmd) == BQ28Z_OK) {
            if ((st = poll_wait_ms(ctx, ctx->profile->rom_enter_delay_ms)) != BQ28Z_OK) { return st; }
            (void)rom_probe_internal(ctx, &in_rom);
        }
    }
    if (!in_rom) { return BQ28Z_ERR_STATE; }
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_rom_recover(bq28z_ctx_t *ctx, bool attempt_exit_fw) {
    bool in_rom = false;
    uint16_t v = 0u;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    if (ctx->hal.i2c_bus_recover) { (void)ctx->hal.i2c_bus_recover(ctx->hal.user_ctx); }
    (void)rom_probe_internal(ctx, &in_rom);
    if (!in_rom) {
        if (bq28z_read_std_u16(ctx, 0x08u, &v) == BQ28Z_OK) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IDLE;
            return BQ28Z_OK;
        }
        return BQ28Z_ERR_I2C_NACK;
    }
    if (attempt_exit_fw) {
        uint8_t exit_tx[2] = { ctx->profile->rom_op_exit, 0x11u };
        {
            uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
            if (ilock != BQ28Z_ILOCK_NONE) { return bq28z_ilock_to_status(ilock); }
        }
        if ((st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, exit_tx, 2u)) != BQ28Z_OK) {
            return st;
        }
        if ((st = poll_wait_ms(ctx, ctx->profile->rom_exit_delay_ms)) != BQ28Z_OK) { return st; }
        if (bq28z_read_std_u16(ctx, 0x08u, &v) == BQ28Z_OK) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IDLE;
            return BQ28Z_OK;
        }
    }
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
    return BQ28Z_OK;
}

#if BQ28Z_ENABLE_ROM_DUMP
bq28z_status_t bq28z_rom_dump_start(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                    uint32_t offset, uint32_t len,
                                    bq28z_rom_chunk_cb_t cb, void *user_ctx) {
    const bq28z_rom_region_desc_t *rdesc;
    uint32_t avail;
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx) || !cb) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    rdesc = bq28z_profile_get_rom_region(ctx->profile, region);
    if (!rdesc || offset >= rdesc->size_bytes) { return BQ28Z_ERR_OUT_OF_RANGE; }
    avail = rdesc->size_bytes - offset;
    uint8_t start_step = 0u;
    uint32_t start_deadline = 0u;
    if (len == 0u || len > avail) { len = avail; }
    if ((st = rom_enter_async_begin(ctx, &start_step, &start_deadline)) != BQ28Z_OK) { return st; }

    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_ROM);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_ROM_DUMP;
    ctx->async_step = start_step;
    ctx->deadline_ms = start_deadline;
    ctx->mode.rom.region = (uint8_t)region;
    ctx->mode.rom.addr = offset;
    ctx->mode.rom.len = len;
    ctx->mode.rom.pos = 0u;
    ctx->mode.rom.cb = cb;
    ctx->mode.rom.cb_ctx = user_ctx;
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_rom_dump(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                              uint32_t offset, uint32_t len,
                              bq28z_rom_chunk_cb_t cb, void *user_ctx) {
    bq28z_status_t st = bq28z_rom_dump_start(ctx, region, offset, len, cb, user_ctx);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}
#endif

#if BQ28Z_ENABLE_ROM_FLASH
static bool is_all_ff(const uint8_t *buf, size_t len) {
    for (size_t i = 0u; i < len; ++i) { if (buf[i] != 0xFFu) { return false; } }
    return true;
}

bq28z_status_t bq28z_rom_flash_begin_start(bq28z_ctx_t *ctx, bool erase_df, bool erase_if) {
    bq28z_status_t st;
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    {
        uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
        if (ilock != BQ28Z_ILOCK_NONE) { return bq28z_ilock_to_status(ilock); }
    }
    uint8_t start_step = 0u;
    uint32_t start_deadline = 0u;
    if ((st = rom_enter_async_begin(ctx, &start_step, &start_deadline)) != BQ28Z_OK) { return st; }

    ctx->rom_regions_erased_mask = (uint8_t)(
        (erase_df ? (1u << (uint8_t)BQ28Z_ROM_REGION_DF) : 0u) |
        (erase_if ? ((1u << (uint8_t)BQ28Z_ROM_REGION_IF) |
                     (1u << (uint8_t)BQ28Z_ROM_REGION_IFIB)) : 0u));
    ctx->rom_regions_written_mask = 0u;
    ctx->rom_bytes_written = 0u;
    ctx->rom_ifib_sig_pending = false;
    ctx->rom_ifib_sig[0] = (uint8_t)(ctx->profile->rom_valid_fw_magic & 0xFFu);
    ctx->rom_ifib_sig[1] = (uint8_t)(ctx->profile->rom_valid_fw_magic >> 8u);

    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_ROM);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_ROM_FLASH_BEGIN;
    ctx->async_step = start_step;
    ctx->deadline_ms = start_deadline;
    ctx->mode.rom.flags = (uint8_t)((erase_df ? 1u : 0u) | (erase_if ? 2u : 0u));
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_rom_flash_write_start(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                           uint32_t addr, const uint8_t *data, size_t len) {
    const bq28z_rom_region_desc_t *rdesc;
    uint32_t rel;
    if (!bq28z_ctx_is_valid(ctx) || !data || len == 0u) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    if (ctx->rom_state != (uint8_t)BQ28Z_ROM_STATE_ERASED &&
        ctx->rom_state != (uint8_t)BQ28Z_ROM_STATE_WRITING) { return BQ28Z_ERR_STATE; }
    rdesc = bq28z_profile_get_rom_region(ctx->profile, region);
    if (!rdesc || addr < rdesc->start_addr) { return BQ28Z_ERR_OUT_OF_RANGE; }
    rel = addr - rdesc->start_addr;
    if (rel >= rdesc->size_bytes || len > (size_t)(rdesc->size_bytes - rel)) {
        return BQ28Z_ERR_OUT_OF_RANGE;
    }

    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_ROM);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_ROM_FLASH_WRITE;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    ctx->mode.rom.region = (uint8_t)region;
    ctx->mode.rom.addr = addr;
    ctx->mode.rom.src = data;
    ctx->mode.rom.len = (uint32_t)len;
    ctx->mode.rom.pos = 0u;
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_rom_flash_end_start(bq28z_ctx_t *ctx, bool exit_to_fw) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    if (bq28z_task_is_busy(ctx)) { return BQ28Z_ERR_BUSY; }
    if (ctx->rom_state != (uint8_t)BQ28Z_ROM_STATE_WRITING || ctx->rom_bytes_written == 0u) {
        return BQ28Z_ERR_STATE;
    }
    /* Refuse to commit 0x5AAF or exit ROM if any erased region was not programmed */
    if ((ctx->rom_regions_written_mask & ctx->rom_regions_erased_mask) != ctx->rom_regions_erased_mask) {
        return BQ28Z_ERR_STATE;
    }
    {
        uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
        if (ilock != BQ28Z_ILOCK_NONE) {
            ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_FAILED;
            return bq28z_ilock_to_status(ilock);
        }
    }
    bq28z_mode_enter_internal(ctx, BQ28Z_MODE_ROM);
    ctx->bus_busy = true;
    ctx->async_op = (uint8_t)BQ28Z_ASYNC_ROM_FLASH_END;
    ctx->async_step = 0u;
    ctx->deadline_ms = ctx->hal.get_tick_ms(ctx->hal.user_ctx);
    ctx->mode.rom.flags = exit_to_fw ? 1u : 0u;
    return BQ28Z_IN_PROGRESS;
}
#endif

bq28z_status_t bq28z_rom_step_internal(bq28z_ctx_t *ctx, uint32_t now) {
    bq28z_status_t st = BQ28Z_ERR_STATE;
    if (!bq28z_time_reached(now, ctx->deadline_ms)) { return BQ28Z_IN_PROGRESS; }
    if (ctx->async_step == 0x80u || ctx->async_step == 0x81u) {
        return rom_enter_async_step(ctx, now);
    }

#if BQ28Z_ENABLE_ROM_DUMP
    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_ROM_DUMP) {
        bq28z_rom_region_t reg = (bq28z_rom_region_t)ctx->mode.rom.region;
        const bq28z_rom_region_desc_t *rdesc = bq28z_profile_get_rom_region(ctx->profile, reg);
        uint8_t row_sz = ctx->profile->rom_row_size;
        if (ctx->async_step == 0u) {
            if ((st = rom_unlock_bank(ctx, (reg == BQ28Z_ROM_REGION_IFIB) ? 0x00B8u : 0x0000u)) != BQ28Z_OK) {
                return st;
            }
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        }
        if (ctx->mode.rom.pos < ctx->mode.rom.len) {
            uint8_t *rx = (uint8_t *)ctx->scratch_aligned;
            uint32_t chunk = ctx->mode.rom.len - ctx->mode.rom.pos;
            uint16_t rom_off = (uint16_t)(rdesc->rom_base_offset + ctx->mode.rom.addr + ctx->mode.rom.pos);
            uint8_t read_op = (reg == BQ28Z_ROM_REGION_DF) ? ctx->profile->rom_op_read_df_row
                                                           : ctx->profile->rom_op_read_if_row;
            if (chunk > row_sz) { chunk = row_sz; }
            if ((st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, rom_off)) != BQ28Z_OK ||
                (st = ctx->hal.i2c_write_read(ctx->hal.user_ctx, ctx->profile->rom_addr7,
                                              &read_op, 1u, rx, (size_t)(1u + row_sz))) != BQ28Z_OK) {
                if (reg == BQ28Z_ROM_REGION_IFIB) { (void)rom_unlock_bank(ctx, 0x0000u); }
                return st;
            }
            if (rx[0] < chunk || rx[0] > BQ28Z_ROM_ROW_MAX) {
                if (reg == BQ28Z_ROM_REGION_IFIB) { (void)rom_unlock_bank(ctx, 0x0000u); }
                return BQ28Z_ERR_VERIFY_MISMATCH;
            }
            st = ctx->mode.rom.cb(reg, rdesc->start_addr + ctx->mode.rom.addr + ctx->mode.rom.pos,
                                  &rx[1], chunk, ctx->mode.rom.cb_ctx);
            if (st != BQ28Z_OK) {
                if (reg == BQ28Z_ROM_REGION_IFIB) { (void)rom_unlock_bank(ctx, 0x0000u); }
                return st;
            }
            ctx->mode.rom.pos += chunk;
            return BQ28Z_IN_PROGRESS;
        }
        if (reg == BQ28Z_ROM_REGION_IFIB) { (void)rom_unlock_bank(ctx, 0x0000u); }
        return BQ28Z_OK;
    }
#endif

#if BQ28Z_ENABLE_ROM_FLASH
    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_ROM_FLASH_BEGIN) {
        bool erase_df = (ctx->mode.rom.flags & 1u) != 0u;
        bool erase_if = (ctx->mode.rom.flags & 2u) != 0u;
        {
            uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
            if (ilock != BQ28Z_ILOCK_NONE) {
                ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_FAILED;
                return bq28z_ilock_to_status(ilock);
            }
        }
        switch (ctx->async_step) {
            case 0u:
                if ((st = rom_unlock_bank(ctx, 0x0000u)) != BQ28Z_OK) { goto fail; }
                ctx->async_step = erase_if ? 1u : 4u;
                return BQ28Z_IN_PROGRESS;
            case 1u:
            case 2u: {
                uint16_t row = (ctx->async_step == 1u) ? 0x0000u : 0x0080u;
                if ((st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, row)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_erase_row, row)) != BQ28Z_OK) { goto fail; }
                ctx->deadline_ms = now + ctx->profile->rom_page_erase_delay_ms;
                ctx->async_step += 1u;
                return BQ28Z_IN_PROGRESS;
            }
            case 3u:
                if ((st = rom_unlock_bank(ctx, 0x00B8u)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, 0x0180u)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_erase_row, 0x0180u)) != BQ28Z_OK) { goto fail; }
                ctx->deadline_ms = now + ctx->profile->rom_page_erase_delay_ms;
                ctx->async_step = 4u;
                return BQ28Z_IN_PROGRESS;
            case 4u:
                if ((st = rom_unlock_bank(ctx, 0x0000u)) != BQ28Z_OK) { goto fail; }
                if (erase_df) {
                    if ((st = rom_write_word(ctx, ctx->profile->rom_op_mass_erase_df,
                                             ctx->profile->rom_unlock_key)) != BQ28Z_OK) { goto fail; }
                    ctx->deadline_ms = now + ctx->profile->rom_df_mass_erase_delay_ms;
                }
                ctx->async_step = 5u;
                return BQ28Z_IN_PROGRESS;
            case 5u:
                if (erase_if) {
                    if ((st = rom_write_word(ctx, ctx->profile->rom_op_mass_erase_if,
                                             ctx->profile->rom_unlock_key)) != BQ28Z_OK) { goto fail; }
                    ctx->deadline_ms = now + ctx->profile->rom_if_mass_erase_delay_ms;
                }
                ctx->async_step = 6u;
                return BQ28Z_IN_PROGRESS;
            default:
                ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_ERASED;
                return BQ28Z_OK;
        }
    }

    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_ROM_FLASH_WRITE) {
        bq28z_rom_region_t reg = (bq28z_rom_region_t)ctx->mode.rom.region;
        const bq28z_rom_region_desc_t *rdesc = bq28z_profile_get_rom_region(ctx->profile, reg);
        if (ctx->async_step == 0u) {
            if ((st = rom_unlock_bank(ctx, (reg == BQ28Z_ROM_REGION_IFIB) ? 0x00B8u : 0x0000u)) != BQ28Z_OK) {
                goto fail;
            }
            ctx->async_step = 1u;
            return BQ28Z_IN_PROGRESS;
        }
        if (ctx->mode.rom.pos < ctx->mode.rom.len) {
            uint8_t *tx = (uint8_t *)ctx->scratch_aligned;
            uint32_t chunk = ctx->mode.rom.len - ctx->mode.rom.pos;
            uint32_t cur_addr = ctx->mode.rom.addr + ctx->mode.rom.pos;
            uint16_t rom_off = (uint16_t)(rdesc->rom_base_offset + (cur_addr - rdesc->start_addr));
            if (chunk > ctx->profile->rom_row_size) { chunk = ctx->profile->rom_row_size; }
            {
                uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
                if (ilock != BQ28Z_ILOCK_NONE) {
                    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_FAILED;
                    return bq28z_ilock_to_status(ilock);
                }
            }
            memcpy(&tx[4], &ctx->mode.rom.src[ctx->mode.rom.pos], chunk);
            /* Intercept IFIB valid-FW signature bytes (0x0000 and 0x0001) even for 1-byte writes */
            if (reg == BQ28Z_ROM_REGION_IFIB) {
                for (uint32_t i = 0u; i < chunk; ++i) {
                    uint32_t byte_off = (uint32_t)rom_off + i;
                    if (byte_off == 0x0000u) {
                        ctx->rom_ifib_sig[0] = tx[4u + i];
                        ctx->rom_ifib_sig_pending = true;
                        tx[4u + i] = 0xFFu;
                    } else if (byte_off == 0x0001u) {
                        ctx->rom_ifib_sig[1] = tx[4u + i];
                        ctx->rom_ifib_sig_pending = true;
                        tx[4u + i] = 0xFFu;
                    }
                }
            }
            if (reg == BQ28Z_ROM_REGION_DF && is_all_ff(&tx[4], chunk)) {
                ctx->rom_bytes_written += chunk;
                ctx->mode.rom.pos += chunk;
                return BQ28Z_IN_PROGRESS;
            }
            if (reg == BQ28Z_ROM_REGION_IFIB) {
                if ((st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, rom_off)) != BQ28Z_OK ||
                    (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK) {
                    goto fail;
                }
            }
            tx[0] = (reg == BQ28Z_ROM_REGION_DF) ? ctx->profile->rom_op_write_df_row
                                                 : ctx->profile->rom_op_write_if_row;
            tx[1] = (uint8_t)(chunk + 2u);
            tx[2] = (uint8_t)(rom_off & 0xFFu);
            tx[3] = (uint8_t)(rom_off >> 8u);
            if ((st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, tx, 4u + chunk)) != BQ28Z_OK) {
                goto fail;
            }
            ctx->rom_bytes_written += chunk;
            ctx->mode.rom.pos += chunk;
            ctx->deadline_ms = now + ((reg == BQ28Z_ROM_REGION_DF) ? ctx->profile->rom_df_row_write_delay_ms
                                    : (reg == BQ28Z_ROM_REGION_IF) ? ctx->profile->rom_if_row_write_delay_ms
                                                                   : ctx->profile->rom_ifib_row_write_delay_ms);
            return BQ28Z_IN_PROGRESS;
        }
        ctx->rom_regions_written_mask |= (uint8_t)(1u << (uint8_t)reg);
        ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_WRITING;
        return BQ28Z_OK;
    }

    if (ctx->async_op == (uint8_t)BQ28Z_ASYNC_ROM_FLASH_END) {
        switch (ctx->async_step) {
            case 0u:
                {
                    uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
                    if (ilock != BQ28Z_ILOCK_NONE) {
                        st = bq28z_ilock_to_status(ilock);
                        goto fail;
                    }
                }
                if (ctx->rom_ifib_sig_pending) {
                    uint8_t sig_tx[6] = {
                        ctx->profile->rom_op_write_if_row, 0x04u, 0x00u, 0x00u,
                        ctx->rom_ifib_sig[0], ctx->rom_ifib_sig[1]
                    };
                    if ((st = rom_unlock_bank(ctx, 0x00B8u)) != BQ28Z_OK ||
                        (st = rom_write_word(ctx, ctx->profile->rom_op_set_offset, 0x0000u)) != BQ28Z_OK ||
                        (st = rom_write_word(ctx, ctx->profile->rom_op_unlock, ctx->profile->rom_unlock_key)) != BQ28Z_OK ||
                        (st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, sig_tx, 6u)) != BQ28Z_OK) {
                        goto fail;
                    }
                    ctx->rom_ifib_sig_pending = false;
                    ctx->deadline_ms = now + ctx->profile->rom_ifib_row_write_delay_ms;
                }
                ctx->async_step = 1u;
                return BQ28Z_IN_PROGRESS;
            case 1u:
                if ((st = rom_unlock_bank(ctx, 0x0000u)) != BQ28Z_OK) { goto fail; }
                if ((ctx->mode.rom.flags & 1u) == 0u) {
                    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IN_ROM;
                    return BQ28Z_OK;
                }
                ctx->deadline_ms = now + 200u;
                ctx->async_step = 2u;
                return BQ28Z_IN_PROGRESS;
            case 2u: {
                uint8_t exit_tx[2] = { ctx->profile->rom_op_exit, 0x11u };
                {
                    uint32_t ilock = bq28z_interlock_check(ctx, BQ28Z_OP_CLASS_ROM_WRITE, false, NULL);
                    if (ilock != BQ28Z_ILOCK_NONE) {
                        st = bq28z_ilock_to_status(ilock);
                        goto fail;
                    }
                }
                if ((st = ctx->hal.i2c_write(ctx->hal.user_ctx, ctx->profile->rom_addr7, exit_tx, 2u)) != BQ28Z_OK) {
                    goto fail;
                }
                ctx->deadline_ms = now + ctx->profile->rom_exit_delay_ms;
                ctx->async_step = 3u;
                return BQ28Z_IN_PROGRESS;
            }
            default: {
                uint16_t v = 0u;
                if (bq28z_read_std_u16_internal(ctx, 0x08u, &v) != BQ28Z_OK) {
                    st = BQ28Z_ERR_STATE;
                    goto fail;
                }
                ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_IDLE;
                return BQ28Z_OK;
            }
        }
    }
fail:
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_FAILED;
    return st;
#endif
    return BQ28Z_ERR_STATE;
}

#if BQ28Z_ENABLE_ROM_FLASH
bq28z_status_t bq28z_rom_flash_begin(bq28z_ctx_t *ctx, bool erase_df, bool erase_if) {
    bq28z_status_t st = bq28z_rom_flash_begin_start(ctx, erase_df, erase_if);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_rom_flash_write(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                     uint32_t addr, const uint8_t *data, size_t len) {
    bq28z_status_t st = bq28z_rom_flash_write_start(ctx, region, addr, data, len);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_rom_flash_end(bq28z_ctx_t *ctx, bool exit_to_fw) {
    bq28z_status_t st = bq28z_rom_flash_end_start(ctx, exit_to_fw);
    return (st == BQ28Z_IN_PROGRESS) ? bq28z_poll_until_done_internal(ctx) : st;
}

bq28z_status_t bq28z_rom_abort(bq28z_ctx_t *ctx) {
    if (!bq28z_ctx_is_valid(ctx)) { return BQ28Z_ERR_INVALID_ARG; }
    bq28z_task_cancel(ctx);
    ctx->rom_state = (uint8_t)BQ28Z_ROM_STATE_FAILED;
    ctx->rom_regions_erased_mask = 0u;
    ctx->rom_regions_written_mask = 0u;
    ctx->rom_bytes_written = 0u;
    ctx->rom_ifib_sig_pending = false;
    return BQ28Z_OK;
}
#endif
#endif
