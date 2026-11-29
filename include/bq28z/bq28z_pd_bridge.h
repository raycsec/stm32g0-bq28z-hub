#ifndef BQ28Z_PD_BRIDGE_H
#define BQ28Z_PD_BRIDGE_H

#include "bq28z_endian.h"
#include "bq28z_types.h"
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* USB-PD Rev 3.x Battery Capabilities Data Block (BCDB, 9 bytes, 0.1 Wh units) */
typedef struct {
    uint16_t vid;
    uint16_t pid;
    uint16_t design_cap_01wh;
    uint16_t last_full_cap_01wh;
    uint8_t  battery_type;
} bq28z_pd_bcdb_t;

/* USB-PD Battery Status Data Object (BSDO, 32-bit packed) */
typedef struct {
    uint16_t battery_pc_01wh;
    uint8_t  battery_info;
} bq28z_pd_bsdo_t;

/* USB-PD Manufacturer Info Data Block (MIDB) fixed-point diagnostic payload */
typedef struct {
    uint16_t vid;
    uint16_t pid;
    uint16_t serial_number;
    uint16_t cycle_count;
    uint16_t cell_delta_mv;
} bq28z_pd_midb_t;

/* Convert (mAh * mV) -> 0.1 Wh using pure integer math: (mAh * mV + 50000) / 100000 */
static inline uint16_t bq28z_pd_mah_mv_to_01wh(uint16_t mah, uint16_t mv) {
    uint32_t uwh = (uint32_t)mah * (uint32_t)mv;
    uint32_t dwh = (uwh + 50000u) / 100000u;
    return (dwh > 0xFFFEu) ? 0xFFFEu : (uint16_t)dwh;
}

static inline void bq28z_pd_build_bcdb(const bq28z_std_info_t *info,
                                       uint16_t nominal_mv,
                                       uint16_t vid, uint16_t pid,
                                       bq28z_pd_bcdb_t *out) {
    if (!info || !out) { return; }
    out->vid = vid;
    out->pid = pid;
    out->design_cap_01wh = bq28z_pd_mah_mv_to_01wh(info->design_cap_mah, nominal_mv);
    out->last_full_cap_01wh = bq28z_pd_mah_mv_to_01wh(info->full_charge_cap_mah, nominal_mv);
    out->battery_type = 0x00u; /* Rechargeable, present */
}

static inline void bq28z_pd_pack_bcdb(const bq28z_pd_bcdb_t *bcdb, uint8_t out9[9]) {
    if (!bcdb || !out9) { return; }
    bq28z_write_le16(&out9[0], bcdb->vid);
    bq28z_write_le16(&out9[2], bcdb->pid);
    bq28z_write_le16(&out9[4], bcdb->design_cap_01wh);
    bq28z_write_le16(&out9[6], bcdb->last_full_cap_01wh);
    out9[8] = bcdb->battery_type;
}

static inline uint32_t bq28z_pd_build_bsdo(const bq28z_std_info_t *info,
                                           uint16_t nominal_mv,
                                           bool present,
                                           bq28z_pd_bsdo_t *out) {
    uint16_t pc = 0xFFFFu;
    uint8_t binfo = 0x00u;
    if (info && present) {
        pc = bq28z_pd_mah_mv_to_01wh(info->remaining_cap_mah, nominal_mv);
        binfo |= (1u << 1u); /* Bit 1: Battery Present */
        if (info->current_ma < -10) {
            binfo |= (1u << 2u); /* Bits 3:2 = 01b Discharging */
        } else if (info->current_ma <= 10) {
            binfo |= (2u << 2u); /* Bits 3:2 = 10b Idle */
        }
    }
    if (out) {
        out->battery_pc_01wh = pc;
        out->battery_info = binfo;
    }
    /* USB-PD BSDO layout: [31:16] Battery PC (0.1 Wh), [15:8] Battery Info, [7:0] Reserved */
    return ((uint32_t)pc << 16u) | ((uint32_t)binfo << 8u);
}

static inline void bq28z_pd_build_midb(const bq28z_std_info_t *info,
                                       const bq28z_ext_status_t *ext,
                                       uint16_t vid, uint16_t pid,
                                       bq28z_pd_midb_t *out) {
    uint16_t delta = 0u;
    if (!out) { return; }
    memset(out, 0, sizeof(*out));
    out->vid = vid;
    out->pid = pid;
    if (info) { out->cycle_count = info->cycle_count; }
    if (ext) {
        out->serial_number = ext->strings.serial_number;
        delta = (ext->da1.cell1_mv >= ext->da1.cell2_mv)
                    ? (uint16_t)(ext->da1.cell1_mv - ext->da1.cell2_mv)
                    : (uint16_t)(ext->da1.cell2_mv - ext->da1.cell1_mv);
        out->cell_delta_mv = delta;
    }
}

#ifdef __cplusplus
}
#endif

#endif
