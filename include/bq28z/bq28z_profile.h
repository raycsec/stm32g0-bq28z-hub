#ifndef BQ28Z_PROFILE_H
#define BQ28Z_PROFILE_H

#include "bq28z_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BQ28Z_PROFILE_REGISTRY_MAX  8u

typedef struct {
    uint16_t addr;
    uint8_t  size;
    bool     is_signed;
} bq28z_df_param_desc_t;

typedef struct {
    uint32_t start_addr;
    uint32_t size_bytes;
    uint16_t rom_base_offset;
} bq28z_rom_region_desc_t;

typedef struct {
    const char *name;
    uint16_t    device_type;
    uint16_t    fw_version;
    uint8_t     normal_addr7;
    uint8_t     rom_addr7;
    uint8_t     mac_cmd_reg;
    uint8_t     mac_data_reg;
    uint8_t     mac_checksum_reg;
    uint8_t     mac_length_reg;
    uint16_t    seal_cmd;
    uint16_t    seal_cmd_fallback;
    uint16_t    reset_cmd;
    uint16_t    enter_rom_cmd;
    uint16_t    enter_rom_legacy_cmd;
    uint16_t    pf_clear_cmd;
    uint16_t    fet_control_cmd;
    uint16_t    gauge_en_cmd;
    uint16_t    security_keys_cmd;
    uint8_t     op_status_sec_shift;
    uint16_t    unseal_inter_word_max_ms;
    uint16_t    unseal_fail_cooldown_ms;
    uint16_t    df_commit_delay_ms;
    uint16_t    rom_enter_delay_ms;
    uint16_t    rom_exit_delay_ms;
    uint16_t    rom_page_erase_delay_ms;
    uint16_t    rom_df_mass_erase_delay_ms;
    uint16_t    rom_if_mass_erase_delay_ms;
    uint16_t    rom_df_row_write_delay_ms;
    uint16_t    rom_if_row_write_delay_ms;
    uint16_t    rom_ifib_row_write_delay_ms;
    uint16_t    rom_verify_delay_ms;
    uint8_t     rom_row_size;
    uint16_t    rom_unlock_key;
    uint16_t    rom_valid_fw_magic;
    uint8_t     rom_op_set_offset;
    uint8_t     rom_op_read_if_row;
    uint8_t     rom_op_write_if_row;
    uint8_t     rom_op_erase_row;
    uint8_t     rom_op_mass_erase_if;
    uint8_t     rom_op_exit;
    uint8_t     rom_op_ctrl_sel;
    uint8_t     rom_op_ctrl_val;
    uint8_t     rom_op_read_ver;
    uint8_t     rom_op_read_df_row;
    uint8_t     rom_op_write_df_row;
    uint8_t     rom_op_mass_erase_df;
    uint8_t     rom_op_read_if_crc;
    uint8_t     rom_op_read_row_crc;
    uint8_t     rom_op_read_df_crc;
    uint8_t     rom_op_unlock;
    bq28z_rom_region_desc_t df_region;
    bq28z_rom_region_desc_t if_region;
    bq28z_rom_region_desc_t ifib_region;
    bq28z_df_param_desc_t   df_params[BQ28Z_DF_PARAM_COUNT];
} bq28z_chip_profile_t;

/* Caller-owned registry: zero mutable globals for full re-entrancy */
typedef struct {
    const bq28z_chip_profile_t *items[BQ28Z_PROFILE_REGISTRY_MAX];
    size_t                      count;
} bq28z_profile_registry_t;

const bq28z_chip_profile_t *bq28z_profile_bq28z610_v017(void);
void bq28z_profile_registry_init(bq28z_profile_registry_t *reg);
bq28z_status_t bq28z_profile_register(bq28z_profile_registry_t *reg,
                                      const bq28z_chip_profile_t *profile);
const bq28z_chip_profile_t *bq28z_profile_find(const bq28z_profile_registry_t *reg,
                                               uint16_t device_type,
                                               uint16_t fw_version);
const bq28z_df_param_desc_t *bq28z_profile_get_df_param(
    const bq28z_chip_profile_t *profile, bq28z_df_param_id_t param_id);
const bq28z_rom_region_desc_t *bq28z_profile_get_rom_region(
    const bq28z_chip_profile_t *profile, bq28z_rom_region_t region);

#ifdef __cplusplus
}
#endif

#endif
