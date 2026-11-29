#ifndef BQ28Z_TYPES_H
#define BQ28Z_TYPES_H

#include "bq28z_config.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BQ28Z_MAC_BLOCK_MAX      32u
#define BQ28Z_STRING_MAX         24u
#define BQ28Z_ROM_ROW_MAX        32u
#define BQ28Z_KEY_CONFIRM_MAGIC  0xA55A5AA5u

typedef enum {
    BQ28Z_IN_PROGRESS = 1,
    BQ28Z_OK = 0,
    BQ28Z_ERR_INVALID_ARG = -1,
    BQ28Z_ERR_I2C_NACK = -2,
    BQ28Z_ERR_I2C_TIMEOUT = -3,
    BQ28Z_ERR_I2C_BUS = -4,
    BQ28Z_ERR_CHECKSUM = -5,
    BQ28Z_ERR_VERIFY_MISMATCH = -6,
    BQ28Z_ERR_SECURITY = -7,
    BQ28Z_ERR_TIMING = -8,
    BQ28Z_ERR_COOLDOWN = -9,
    BQ28Z_ERR_POWER_UNSAFE = -10,
    BQ28Z_ERR_STATE = -11,
    BQ28Z_ERR_OUT_OF_RANGE = -12,
    BQ28Z_ERR_UNSUPPORTED = -13,
    BQ28Z_ERR_ABORTED = -14,
    BQ28Z_ERR_INTERLOCK = -15,
    BQ28Z_ERR_BUSY = -16,
    BQ28Z_ERR_NO_SESSION = -17
} bq28z_status_t;

typedef enum {
    BQ28Z_ILOCK_NONE              = 0u,
    BQ28Z_ILOCK_POWER_RAIL        = (1u << 0u),
    BQ28Z_ILOCK_TEMP_OUT_OF_RANGE = (1u << 1u),
    BQ28Z_ILOCK_CURRENT_TOO_HIGH  = (1u << 2u),
    BQ28Z_ILOCK_PRES_ASSERTED     = (1u << 3u),
    BQ28Z_ILOCK_BUS_FAULT         = (1u << 4u),
    BQ28Z_ILOCK_SEC_INSUFFICIENT  = (1u << 5u),
    BQ28Z_ILOCK_NO_HANDSHAKE      = (1u << 6u)
} bq28z_interlock_flag_t;

typedef enum {
    BQ28Z_SEC_RESERVED = 0,
    BQ28Z_SEC_FULL_ACCESS = 1,
    BQ28Z_SEC_UNSEALED = 2,
    BQ28Z_SEC_SEALED = 3
} bq28z_sec_state_t;

typedef enum {
    BQ28Z_ROM_REGION_DF = 0,
    BQ28Z_ROM_REGION_IF = 1,
    BQ28Z_ROM_REGION_IFIB = 2
} bq28z_rom_region_t;

typedef enum {
    BQ28Z_DF_PARAM_CYCLE_COUNT = 0,
    BQ28Z_DF_PARAM_QMAX_CELL1,
    BQ28Z_DF_PARAM_QMAX_CELL2,
    BQ28Z_DF_PARAM_QMAX_PACK,
    BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH,
    BQ28Z_DF_PARAM_DESIGN_CAPACITY_CWH,
    BQ28Z_DF_PARAM_DESIGN_VOLTAGE_MV,
    BQ28Z_DF_PARAM_CHG_VOLTAGE_STD_MV,
    BQ28Z_DF_PARAM_CHG_CURRENT_STD_LOW_MA,
    BQ28Z_DF_PARAM_CHG_CURRENT_STD_MED_MA,
    BQ28Z_DF_PARAM_CHG_CURRENT_STD_HIGH_MA,
    BQ28Z_DF_PARAM_UPDATE_STATUS,
    BQ28Z_DF_PARAM_FET_OPTIONS,
    BQ28Z_DF_PARAM_I2C_CONFIG,
    BQ28Z_DF_PARAM_DA_CONFIG,
    BQ28Z_DF_PARAM_ENABLED_PROT_A,
    BQ28Z_DF_PARAM_ENABLED_PROT_B,
    BQ28Z_DF_PARAM_ENABLED_PROT_C,
    BQ28Z_DF_PARAM_ENABLED_PROT_D,
    BQ28Z_DF_PARAM_ENABLED_PF_A,
    BQ28Z_DF_PARAM_ENABLED_PF_B,
    BQ28Z_DF_PARAM_ENABLED_PF_C,
    BQ28Z_DF_PARAM_SERIAL_NUMBER,
    BQ28Z_DF_PARAM_COUNT
} bq28z_df_param_id_t;

typedef struct {
    int16_t  at_rate_ma;
    uint16_t at_rate_tte_min;
    uint16_t temp_01k;
    uint16_t voltage_mv;
    uint16_t battery_status;
    int16_t  current_ma;
    uint16_t remaining_cap_mah;
    uint16_t full_charge_cap_mah;
    uint16_t charging_current_ma;
    uint16_t charging_voltage_mv;
    uint16_t avg_tte_min;
    uint16_t avg_ttf_min;
    int16_t  standby_current_ma;
    uint16_t standby_tte_min;
    int16_t  max_load_current_ma;
    uint16_t max_load_tte_min;
    int16_t  avg_power_10mw;
    uint16_t btp_discharge_set_mah;
    uint16_t btp_charge_set_mah;
    uint16_t cycle_count;
    uint16_t rsoc_pct;
    uint16_t soh_pct;
    uint16_t design_cap_mah;
} bq28z_std_info_t;

typedef struct {
    uint16_t device_type;
    uint16_t fw_version;
    uint16_t fw_build;
    uint16_t fw_type;
    uint16_t it_version;
    uint8_t  fw_reserved;
    uint8_t  fw_edition;
    uint16_t hw_version;
    uint16_t chem_id;
} bq28z_identity_t;

typedef struct {
    uint16_t cell1_mv;
    uint16_t cell2_mv;
    uint16_t bat_mv;
    uint16_t pack_mv;
    int16_t  cell1_ma;
    int16_t  cell2_ma;
    int16_t  cell1_power_10mw;
    int16_t  cell2_power_10mw;
    int16_t  power_10mw;
    int16_t  avg_power_10mw;
} bq28z_da_status1_t;

typedef struct {
    uint16_t int_temp_01k;
    uint16_t ts1_temp_01k;
    uint16_t cell_temp_01k;
    uint16_t fet_temp_01k;
} bq28z_da_status2_t;

typedef struct {
    uint16_t true_rem_q_mah;
    uint16_t true_rem_e_cwh;
    uint16_t init_q_mah;
    uint16_t init_e_cwh;
    uint16_t t_sim_01k;
    uint16_t t_ambient_01k;
    uint16_t ra_scale;
    uint16_t comp_res;
    uint16_t dod0_cell1;
    uint16_t dod0_cell2;
    uint16_t qmax_cell1_mah;
    uint16_t qmax_cell2_mah;
    uint32_t state_time_s;
} bq28z_it_status_t;

typedef struct {
    char     manufacturer_name[BQ28Z_STRING_MAX];
    char     device_name[BQ28Z_STRING_MAX];
    uint16_t serial_number;
    uint8_t  mfg_info[BQ28Z_MAC_BLOCK_MAX];
    uint8_t  mfg_info_len;
} bq28z_strings_t;

typedef struct {
    bq28z_identity_t   id;
    uint32_t           safety_alert;
    uint32_t           safety_status;
    uint32_t           pf_alert;
    uint32_t           pf_status;
    uint32_t           operation_status;
    uint32_t           charging_status;
    uint32_t           gauging_status;
    uint16_t           manufacturing_status;
    bq28z_sec_state_t  sec_state;
    bq28z_da_status1_t da1;
    bq28z_da_status2_t da2;
    bq28z_it_status_t  it;
    bq28z_strings_t    strings;
} bq28z_ext_status_t;

typedef bq28z_status_t (*bq28z_rom_chunk_cb_t)(bq28z_rom_region_t region,
                                               uint32_t addr,
                                               const uint8_t *data,
                                               size_t len,
                                               void *user_ctx);


typedef bq28z_status_t bq28z_err_t;
typedef bq28z_std_info_t bq28z_info_t;

typedef struct {
    uint16_t voltage_mv;
    int16_t  current_ma;
    uint16_t temp_01k;
    uint16_t battery_status;
    uint16_t charging_current_ma;
    uint16_t charging_voltage_mv;
    uint16_t rsoc_pct;
    uint32_t safety_status;
    uint32_t pf_status;
} bq28z_fast_info_t;

typedef struct {
    uint16_t cycle_count;
    uint16_t soh_pct;
    uint16_t design_cap_mah;
    uint16_t qmax_cell1_mah;
    uint16_t qmax_cell2_mah;
    uint16_t device_type;
    uint16_t fw_version;
} bq28z_slow_info_t;

typedef enum {
    BQ28Z_HP_ABSENT = 0,
    BQ28Z_HP_DEBOUNCE,
    BQ28Z_HP_PROBE,
    BQ28Z_HP_ONLINE,
    BQ28Z_HP_FAULT
} bq28z_hotplug_state_t;

typedef struct {
    uint32_t state_enter_ms;
    uint16_t debounce_ms;
    uint8_t  state;
    uint8_t  fault_retries;
} bq28z_hotplug_t;

#ifdef __cplusplus
}
#endif

#endif
