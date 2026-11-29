#ifndef BQ28Z_H
#define BQ28Z_H

#include "bq28z_config.h"
#include "bq28z_hal.h"
#include "bq28z_interlock.h"
#include "bq28z_profile.h"
#include "bq28z_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BQ28Z_MODE_IDLE = 0,
    BQ28Z_MODE_TELEMETRY,
    BQ28Z_MODE_SECURITY,
    BQ28Z_MODE_DF,
    BQ28Z_MODE_ROM
} bq28z_mode_tag_t;

typedef enum {
    BQ28Z_ROM_STATE_IDLE = 0,
    BQ28Z_ROM_STATE_IN_ROM,
    BQ28Z_ROM_STATE_ERASED,
    BQ28Z_ROM_STATE_WRITING,
    BQ28Z_ROM_STATE_FAILED
} bq28z_rom_state_t;

typedef enum {
    BQ28Z_ASYNC_NONE = 0,
    BQ28Z_ASYNC_WAIT_DELAY,
    BQ28Z_ASYNC_MAC_READ,
    BQ28Z_ASYNC_INFO_STD,
    BQ28Z_ASYNC_SEC_UNLOCK,
    BQ28Z_ASYNC_SEC_SEAL,
    BQ28Z_ASYNC_DF_READ,
    BQ28Z_ASYNC_DF_WRITE,
    BQ28Z_ASYNC_ROM_DUMP,
    BQ28Z_ASYNC_ROM_FLASH_BEGIN,
    BQ28Z_ASYNC_ROM_FLASH_WRITE,
    BQ28Z_ASYNC_ROM_FLASH_END
} bq28z_async_op_t;

typedef void (*bq28z_done_cb_t)(bq28z_status_t status, void *user_ctx);

/* Fields ordered by descending alignment to minimize padding on Cortex-M0+ */
typedef struct bq28z_ctx_s {
    const bq28z_chip_profile_t *profile;
    bq28z_done_cb_t             done_cb;
    void                       *done_ctx;
    bq28z_hal_t                 hal;
    uint32_t                    deadline_ms;
    uint32_t                    last_interlock_mask;
#if BQ28Z_ENABLE_SECURITY
    uint32_t                    last_sec_fail_tick_ms;
#endif
    bq28z_status_t              last_status;
    /* Tagged-union mode overlay: RAM scales with max(active_mode), never sum */
    union {
        struct {
            uint8_t *out;
            size_t  *out_len;
            size_t   max_len;
            bq28z_std_info_t *std_out;
            uint16_t subcmd;
        } telem;
#if BQ28Z_ENABLE_SECURITY
        struct {
            uint32_t key_unseal;
            uint32_t key_fa;
            uint32_t word1_tick_ms;
            uint8_t  target_stage;
        } sec;
#endif
#if BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE
        struct {
            const uint8_t *src;
            uint8_t       *dst;
            size_t         len;
            size_t         off;
            size_t         chunk;
            uint16_t       addr;
        } df;
#endif
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
        struct {
            bq28z_rom_chunk_cb_t cb;
            void                *cb_ctx;
            const uint8_t       *src;
            uint32_t             addr;
            uint32_t             len;
            uint32_t             pos;
            uint8_t              region;
            uint8_t              flags;
        } rom;
#endif
    } mode;
    /* Shared 4-byte aligned scratchpad across MAC / DF / ROM row transfers */
    uint32_t                    scratch_aligned[BQ28Z_SCRATCH_SIZE / 4u];
#if BQ28Z_ENABLE_ROM_FLASH
    uint32_t                    rom_bytes_written;
    uint8_t                     rom_regions_erased_mask;
    uint8_t                     rom_regions_written_mask;
    uint8_t                     rom_ifib_sig[2];
    bool                        rom_ifib_sig_pending;
#endif
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
    uint8_t                     rom_state;
#endif
#if BQ28Z_ENABLE_SECURITY
    bool                        has_sec_fail;
#endif
    uint8_t                     mode_tag;
    uint8_t                     async_op;
    uint8_t                     async_step;
    uint8_t                     cb_suppress;
    bool                        bus_busy;
} bq28z_ctx_t;

BQ28Z_STATIC_ASSERT((BQ28Z_SCRATCH_SIZE % 4u) == 0u && BQ28Z_SCRATCH_SIZE >= 36u,
                    scratch_align_and_size);

uint32_t bq28z_get_compiled_caps(void);

bq28z_status_t bq28z_init(bq28z_ctx_t *ctx, const bq28z_hal_t *hal,
                          const bq28z_chip_profile_t *profile);

/* Tick-driven state machine (never calls delay_ms; write/ROM *_start runs pre-flight interlock/ROM-entry before returning BQ28Z_IN_PROGRESS) */
bq28z_status_t bq28z_poll(bq28z_ctx_t *ctx, uint32_t now_ms);
bq28z_status_t bq28z_task_step(bq28z_ctx_t *ctx);
bool bq28z_task_is_busy(const bq28z_ctx_t *ctx);
void bq28z_task_cancel(bq28z_ctx_t *ctx);
void bq28z_set_done_cb(bq28z_ctx_t *ctx, bq28z_done_cb_t cb, void *user_ctx);

bq28z_status_t bq28z_bus_recover(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_read_std_u16(bq28z_ctx_t *ctx, uint8_t reg, uint16_t *out);
bq28z_status_t bq28z_mac_cmd(bq28z_ctx_t *ctx, uint16_t subcmd);
bq28z_status_t bq28z_mac_read_start(bq28z_ctx_t *ctx, uint16_t subcmd,
                                    uint8_t *out, size_t max_len, size_t *out_len);
bq28z_status_t bq28z_mac_read(bq28z_ctx_t *ctx, uint16_t subcmd,
                              uint8_t *out, size_t max_len, size_t *out_len);
bq28z_status_t bq28z_mac_write(bq28z_ctx_t *ctx, uint16_t subcmd,
                               const uint8_t *data, size_t len);

/* Always-included SEALED telemetry */
bq28z_status_t bq28z_info_read_fast(bq28z_ctx_t *ctx, bq28z_fast_info_t *out);
bq28z_status_t bq28z_info_read_slow(bq28z_ctx_t *ctx, bq28z_slow_info_t *out);
void bq28z_hotplug_init(bq28z_hotplug_t *hp, uint16_t debounce_ms);
bq28z_hotplug_state_t bq28z_hotplug_step(bq28z_ctx_t *ctx, bq28z_hotplug_t *hp,
                                         bool phys_present, uint32_t now_ms);

bq28z_status_t bq28z_info_read_std_start(bq28z_ctx_t *ctx, bq28z_std_info_t *out);
bq28z_status_t bq28z_info_read_std(bq28z_ctx_t *ctx, bq28z_std_info_t *out);
bq28z_status_t bq28z_info_read_identity(bq28z_ctx_t *ctx, bq28z_identity_t *out);
bq28z_status_t bq28z_info_read_op_status(bq28z_ctx_t *ctx, uint32_t *raw_out,
                                         bq28z_sec_state_t *sec_out);

#if BQ28Z_ENABLE_EXT_STATUS
bq28z_status_t bq28z_info_read_ext_status(bq28z_ctx_t *ctx, bq28z_ext_status_t *out);
#endif

#if BQ28Z_ENABLE_SECURITY
bq28z_status_t bq28z_sec_unlock_start(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                      uint32_t full_access_key, uint8_t stage_mode);
bq28z_status_t bq28z_sec_seal_start(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_unseal(bq28z_ctx_t *ctx, uint32_t unseal_key);
bq28z_status_t bq28z_sec_full_access(bq28z_ctx_t *ctx, uint32_t full_access_key);
bq28z_status_t bq28z_sec_unlock_full(bq28z_ctx_t *ctx, uint32_t unseal_key,
                                     uint32_t full_access_key);
bq28z_status_t bq28z_sec_seal(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_reset(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_pf_clear(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_fet_control(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_sec_gauge_en(bq28z_ctx_t *ctx);
#endif

#if BQ28Z_ENABLE_DF_READ
bq28z_status_t bq28z_df_read_start(bq28z_ctx_t *ctx, uint16_t addr,
                                   uint8_t *out, size_t len);
bq28z_status_t bq28z_df_read(bq28z_ctx_t *ctx, uint16_t addr,
                             uint8_t *out, size_t len);
bq28z_status_t bq28z_df_get_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t *val_out);
bq28z_status_t bq28z_df_dump(bq28z_ctx_t *ctx, uint16_t start_addr, size_t len,
                             bq28z_rom_chunk_cb_t cb, void *user_ctx);
#endif

#if BQ28Z_ENABLE_DF_WRITE
bq28z_status_t bq28z_df_write_start(bq28z_ctx_t *ctx, uint16_t addr,
                                    const uint8_t *data, size_t len);
bq28z_status_t bq28z_df_write(bq28z_ctx_t *ctx, uint16_t addr,
                              const uint8_t *data, size_t len);
bq28z_status_t bq28z_df_set_param(bq28z_ctx_t *ctx, bq28z_df_param_id_t param_id,
                                  int32_t value);
bq28z_status_t bq28z_df_restore(bq28z_ctx_t *ctx, uint16_t start_addr,
                                const uint8_t *image, size_t len);
bq28z_status_t bq28z_df_update_security_keys(bq28z_ctx_t *ctx,
                                             uint32_t new_unseal_key,
                                             uint32_t new_full_access_key,
                                             uint32_t confirm_magic,
                                             uint32_t confirm_magic_repeat);
#endif

#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
bq28z_status_t bq28z_rom_probe(bq28z_ctx_t *ctx, bool *in_rom_out);
bq28z_status_t bq28z_rom_enter(bq28z_ctx_t *ctx);
bq28z_status_t bq28z_rom_recover(bq28z_ctx_t *ctx, bool attempt_exit_fw);
#endif

#if BQ28Z_ENABLE_ROM_DUMP
bq28z_status_t bq28z_rom_dump_start(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                    uint32_t offset, uint32_t len,
                                    bq28z_rom_chunk_cb_t cb, void *user_ctx);
bq28z_status_t bq28z_rom_dump(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                              uint32_t offset, uint32_t len,
                              bq28z_rom_chunk_cb_t cb, void *user_ctx);
#endif

#if BQ28Z_ENABLE_ROM_FLASH
bq28z_status_t bq28z_rom_flash_begin_start(bq28z_ctx_t *ctx, bool erase_df, bool erase_if);
bq28z_status_t bq28z_rom_flash_begin(bq28z_ctx_t *ctx, bool erase_df, bool erase_if);
bq28z_status_t bq28z_rom_flash_write_start(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                           uint32_t addr, const uint8_t *data, size_t len);
bq28z_status_t bq28z_rom_flash_write(bq28z_ctx_t *ctx, bq28z_rom_region_t region,
                                     uint32_t addr, const uint8_t *data, size_t len);
bq28z_status_t bq28z_rom_flash_end_start(bq28z_ctx_t *ctx, bool exit_to_fw);
bq28z_status_t bq28z_rom_flash_end(bq28z_ctx_t *ctx, bool exit_to_fw);
bq28z_status_t bq28z_rom_abort(bq28z_ctx_t *ctx);
#endif

#ifdef __cplusplus
}
#endif

#endif
