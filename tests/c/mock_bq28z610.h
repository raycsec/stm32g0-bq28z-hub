#ifndef MOCK_BQ28Z610_H
#define MOCK_BQ28Z610_H

#include "bq28z/bq28z.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t           df[8192];
    uint8_t           if_mem[57344];
    uint8_t           ifib[512];
    bq28z_sec_state_t sec_state;
    bool              in_rom;
    uint16_t          rom_bank;
    uint16_t          rom_ctrl_reg;
    uint16_t          rom_offset;
    bool              rom_unlocked;
    uint32_t          unseal_key;
    uint32_t          full_access_key;
    bool              key_word1_pending;
    uint16_t          key_word1;
    uint32_t          key_word1_tick_ms;
    uint16_t          mac_last_cmd;
    uint8_t           mac_buf[32];
    uint8_t           mac_len;
    uint8_t           mac_staged_data[32];
    size_t            mac_staged_len;
    uint32_t          tick_ms;
    uint16_t          sim_temp_01k;
    int16_t           sim_current_ma;
    bool              power_safe;
    bool              bus_healthy;
    bool              inject_bus_fault_once;
    uint32_t          inject_inter_word_delay_ms;
    bool              use_legacy_seal_only;
    uint32_t          bus_recover_count;
    uint32_t          reset_count;
    uint32_t          pf_clear_count;
    uint32_t          fet_ctrl_count;
    uint32_t          gauge_en_count;
    uint32_t          yield_count;
    bool              pres_asserted_low;
} mock_bq28z610_t;

void mock_bq28z610_init(mock_bq28z610_t *dev, uint32_t unseal_key, uint32_t full_access_key);
void mock_bq28z610_bind_hal(mock_bq28z610_t *dev, bq28z_hal_t *hal_out);

#ifdef __cplusplus
}
#endif

#endif
