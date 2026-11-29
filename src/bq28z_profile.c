#include "bq28z/bq28z_profile.h"
#include <string.h>

static const bq28z_chip_profile_t k_profile_bq28z610_v017 = {
    .name = "bq28z610_v0_17",
    .device_type = 0x2610u,
    .fw_version = 0x0017u,
    .normal_addr7 = 0x55u,
    .rom_addr7 = 0x0Bu,
    .mac_cmd_reg = 0x3Eu,
    .mac_data_reg = 0x40u,
    .mac_checksum_reg = 0x60u,
    .mac_length_reg = 0x61u,
    /* v0.17 targetinfo.xml declares 0x0040; TRM SLUUA65 lists 0x0030 */
    .seal_cmd = 0x0040u,
    .seal_cmd_fallback = 0x0030u,
    .reset_cmd = 0x0041u,
    .enter_rom_cmd = 0x0F00u,
    .enter_rom_legacy_cmd = 0x0033u,
    .pf_clear_cmd = 0x0029u,
    .fet_control_cmd = 0x0022u,
    .gauge_en_cmd = 0x0021u,
    .security_keys_cmd = 0x0035u,
    .op_status_sec_shift = 8u,
    .unseal_inter_word_max_ms = 4000u,
    .unseal_fail_cooldown_ms = 4500u,
    .df_commit_delay_ms = 100u,
    .rom_enter_delay_ms = 1000u,
    .rom_exit_delay_ms = 1000u,
    .rom_page_erase_delay_ms = 250u,
    .rom_df_mass_erase_delay_ms = 400u,
    .rom_if_mass_erase_delay_ms = 250u,
    .rom_df_row_write_delay_ms = 3u,
    .rom_if_row_write_delay_ms = 2u,
    .rom_ifib_row_write_delay_ms = 100u,
    .rom_verify_delay_ms = 50u,
    .rom_row_size = 32u,
    .rom_unlock_key = 0x83DEu,
    .rom_valid_fw_magic = 0x5AAFu,
    .rom_op_set_offset = 0x00u,
    .rom_op_read_if_row = 0x02u,
    .rom_op_write_if_row = 0x05u,
    .rom_op_erase_row = 0x06u,
    .rom_op_mass_erase_if = 0x07u,
    .rom_op_exit = 0x08u,
    .rom_op_ctrl_sel = 0x09u,
    .rom_op_ctrl_val = 0x0Au,
    .rom_op_read_ver = 0x0Du,
    .rom_op_read_df_row = 0x0Eu,
    .rom_op_write_df_row = 0x0Fu,
    .rom_op_mass_erase_df = 0x11u,
    .rom_op_read_if_crc = 0x12u,
    .rom_op_read_row_crc = 0x13u,
    .rom_op_read_df_crc = 0x14u,
    .rom_op_unlock = 0x1Au,
    .df_region   = { .start_addr = 0x004000u, .size_bytes = 8192u,  .rom_base_offset = 0x4000u },
    .if_region   = { .start_addr = 0x100000u, .size_bytes = 57344u, .rom_base_offset = 0x0000u },
    .ifib_region = { .start_addr = 0x140000u, .size_bytes = 512u,   .rom_base_offset = 0x0000u },
    .df_params = {
        [BQ28Z_DF_PARAM_CYCLE_COUNT]            = { 0x4240u, 2u, false },
        [BQ28Z_DF_PARAM_QMAX_CELL1]             = { 0x4206u, 2u, true  },
        [BQ28Z_DF_PARAM_QMAX_CELL2]             = { 0x4208u, 2u, true  },
        [BQ28Z_DF_PARAM_QMAX_PACK]              = { 0x420Au, 2u, true  },
        [BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH]    = { 0x462Au, 2u, true  },
        [BQ28Z_DF_PARAM_DESIGN_CAPACITY_CWH]    = { 0x462Cu, 2u, true  },
        [BQ28Z_DF_PARAM_DESIGN_VOLTAGE_MV]      = { 0x462Eu, 2u, true  },
        [BQ28Z_DF_PARAM_CHG_VOLTAGE_STD_MV]     = { 0x466Eu, 2u, true  },
        [BQ28Z_DF_PARAM_CHG_CURRENT_STD_LOW_MA] = { 0x4670u, 2u, true  },
        [BQ28Z_DF_PARAM_CHG_CURRENT_STD_MED_MA] = { 0x4672u, 2u, true  },
        [BQ28Z_DF_PARAM_CHG_CURRENT_STD_HIGH_MA]= { 0x4674u, 2u, true  },
        [BQ28Z_DF_PARAM_UPDATE_STATUS]          = { 0x420Eu, 1u, false },
        [BQ28Z_DF_PARAM_FET_OPTIONS]            = { 0x4600u, 1u, false },
        [BQ28Z_DF_PARAM_I2C_CONFIG]             = { 0x4602u, 1u, false },
        [BQ28Z_DF_PARAM_DA_CONFIG]              = { 0x469Bu, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PROT_A]         = { 0x46AFu, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PROT_B]         = { 0x46B0u, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PROT_C]         = { 0x46B1u, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PROT_D]         = { 0x46B2u, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PF_A]           = { 0x46FCu, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PF_B]           = { 0x46FDu, 1u, false },
        [BQ28Z_DF_PARAM_ENABLED_PF_C]           = { 0x46FEu, 1u, false },
        [BQ28Z_DF_PARAM_SERIAL_NUMBER]          = { 0x4069u, 2u, false }
    }
};

const bq28z_chip_profile_t *bq28z_profile_bq28z610_v017(void) {
    return &k_profile_bq28z610_v017;
}

void bq28z_profile_registry_init(bq28z_profile_registry_t *reg) {
    if (!reg) { return; }
    memset(reg, 0, sizeof(*reg));
}

bq28z_status_t bq28z_profile_register(bq28z_profile_registry_t *reg,
                                      const bq28z_chip_profile_t *profile) {
    size_t limit;
    if (!reg || !profile) { return BQ28Z_ERR_INVALID_ARG; }
    if (profile->rom_row_size == 0u || profile->rom_row_size > BQ28Z_ROM_ROW_MAX ||
        profile->op_status_sec_shift > 30u || profile->normal_addr7 == 0u ||
        profile->rom_addr7 == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    limit = (reg->count < BQ28Z_PROFILE_REGISTRY_MAX)
                ? reg->count
                : (size_t)BQ28Z_PROFILE_REGISTRY_MAX;
    for (size_t i = 0u; i < limit; ++i) {
        const bq28z_chip_profile_t *cur = reg->items[i];
        if (cur == profile ||
            (cur && cur->device_type == profile->device_type &&
             cur->fw_version == profile->fw_version)) {
            reg->items[i] = profile;
            return BQ28Z_OK;
        }
    }
    if (reg->count >= BQ28Z_PROFILE_REGISTRY_MAX) { return BQ28Z_ERR_OUT_OF_RANGE; }
    reg->items[reg->count++] = profile;
    return BQ28Z_OK;
}

const bq28z_chip_profile_t *bq28z_profile_find(const bq28z_profile_registry_t *reg,
                                               uint16_t device_type,
                                               uint16_t fw_version) {
    if (reg) {
        size_t limit = (reg->count < BQ28Z_PROFILE_REGISTRY_MAX)
                           ? reg->count
                           : (size_t)BQ28Z_PROFILE_REGISTRY_MAX;
        const bq28z_chip_profile_t *wildcard = NULL;
        for (size_t i = 0u; i < limit; ++i) {
            const bq28z_chip_profile_t *p = reg->items[i];
            if (!p || p->device_type != device_type) { continue; }
            if (fw_version != 0u && p->fw_version == fw_version) {
                return p;
            }
            if (!wildcard && (p->fw_version == 0u || fw_version == 0u)) {
                wildcard = p;
            }
        }
        if (wildcard) { return wildcard; }
    }
    if (device_type == k_profile_bq28z610_v017.device_type &&
        (fw_version == 0u || fw_version == k_profile_bq28z610_v017.fw_version)) {
        return &k_profile_bq28z610_v017;
    }
    return NULL;
}

const bq28z_df_param_desc_t *bq28z_profile_get_df_param(
    const bq28z_chip_profile_t *profile, bq28z_df_param_id_t param_id) {
    if (!profile || (unsigned)param_id >= (unsigned)BQ28Z_DF_PARAM_COUNT) { return NULL; }
    return &profile->df_params[param_id];
}

const bq28z_rom_region_desc_t *bq28z_profile_get_rom_region(
    const bq28z_chip_profile_t *profile, bq28z_rom_region_t region) {
    if (!profile) { return NULL; }
    switch (region) {
        case BQ28Z_ROM_REGION_DF:   return &profile->df_region;
        case BQ28Z_ROM_REGION_IF:   return &profile->if_region;
        case BQ28Z_ROM_REGION_IFIB: return &profile->ifib_region;
        default:                    return NULL;
    }
}
