#ifndef BQ28Z_I2C_MUX_H
#define BQ28Z_I2C_MUX_H

#include "bq28z_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef bq28z_status_t (*bq28z_mux_bus_write_fn)(void *user_ctx, uint8_t addr7,
                                                 const uint8_t *tx, size_t tx_len);
typedef bq28z_status_t (*bq28z_mux_bus_read_fn)(void *user_ctx, uint8_t addr7,
                                                uint8_t *rx, size_t rx_len);
typedef bq28z_status_t (*bq28z_mux_bus_write_read_fn)(void *user_ctx, uint8_t addr7,
                                                      const uint8_t *tx, size_t tx_len,
                                                      uint8_t *rx, size_t rx_len);
typedef bq28z_status_t (*bq28z_mux_bus_recover_fn)(void *user_ctx);

/*
 * Portable, zero-global I2C multiplexer adapter (e.g. TI TCA9548A / PCA9548A,
 * 7-bit address 0x70..0x77) enabling 2..8 fixed-address bq28z610 (0x55/0x0B)
 * battery slots to share a single hardware or software I2C bus.
 *
 * Caches active_mask to avoid redundant mux writes on consecutive transfers
 * targeting the same battery slot; invalidates cache on bus error/recovery.
 */
typedef struct {
    bq28z_mux_bus_write_fn      bus_write;
    bq28z_mux_bus_read_fn       bus_read;
    bq28z_mux_bus_write_read_fn bus_write_read;
    bq28z_mux_bus_recover_fn    bus_recover;
    void                       *bus_ctx;
    uint8_t                     mux_addr7;    /* typically 0x70u..0x77u */
    uint8_t                     active_mask;  /* cached channel bitmask (0 = unknown/deselected) */
} bq28z_i2c_mux_t;

typedef struct {
    bq28z_i2c_mux_t *mux;
    uint8_t          channel_mask; /* e.g. (uint8_t)(1u << slot_id) for TCA9548A ch 0..7 */
} bq28z_i2c_mux_slot_t;

static inline void bq28z_i2c_mux_init(bq28z_i2c_mux_t *mux, uint8_t mux_addr7,
                                      bq28z_mux_bus_write_fn wr,
                                      bq28z_mux_bus_read_fn rd,
                                      bq28z_mux_bus_write_read_fn wr_rd,
                                      bq28z_mux_bus_recover_fn rec,
                                      void *bus_ctx) {
    if (!mux) { return; }
    mux->bus_write = wr;
    mux->bus_read = rd;
    mux->bus_write_read = wr_rd;
    mux->bus_recover = rec;
    mux->bus_ctx = bus_ctx;
    mux->mux_addr7 = mux_addr7;
    mux->active_mask = 0u;
}

static inline void bq28z_i2c_mux_slot_init(bq28z_i2c_mux_slot_t *slot,
                                           bq28z_i2c_mux_t *mux, uint8_t channel_index) {
    if (!slot) { return; }
    slot->mux = mux;
    slot->channel_mask = (channel_index < 8u) ? (uint8_t)(1u << channel_index) : 0u;
}

static inline bq28z_status_t bq28z_i2c_mux_select_internal(bq28z_i2c_mux_slot_t *slot) {
    bq28z_i2c_mux_t *m;
    bq28z_status_t st;
    if (!slot || !slot->mux || !slot->mux->bus_write || slot->channel_mask == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    m = slot->mux;
    if (m->active_mask == slot->channel_mask) {
        return BQ28Z_OK;
    }
    st = m->bus_write(m->bus_ctx, m->mux_addr7, &slot->channel_mask, 1u);
    if (st == BQ28Z_OK) {
        m->active_mask = slot->channel_mask;
    } else {
        m->active_mask = 0u;
    }
    return st;
}

static inline bq28z_status_t bq28z_i2c_mux_write(void *user_ctx, uint8_t addr7,
                                                 const uint8_t *tx, size_t tx_len) {
    bq28z_i2c_mux_slot_t *slot = (bq28z_i2c_mux_slot_t *)user_ctx;
    bq28z_status_t st = bq28z_i2c_mux_select_internal(slot);
    if (st != BQ28Z_OK) { return st; }
    st = slot->mux->bus_write(slot->mux->bus_ctx, addr7, tx, tx_len);
    if (st == BQ28Z_ERR_I2C_BUS || st == BQ28Z_ERR_I2C_TIMEOUT) {
        slot->mux->active_mask = 0u;
    }
    return st;
}

static inline bq28z_status_t bq28z_i2c_mux_read(void *user_ctx, uint8_t addr7,
                                                uint8_t *rx, size_t rx_len) {
    bq28z_i2c_mux_slot_t *slot = (bq28z_i2c_mux_slot_t *)user_ctx;
    bq28z_status_t st;
    if (!slot || !slot->mux || !slot->mux->bus_read) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_i2c_mux_select_internal(slot);
    if (st != BQ28Z_OK) { return st; }
    st = slot->mux->bus_read(slot->mux->bus_ctx, addr7, rx, rx_len);
    if (st == BQ28Z_ERR_I2C_BUS || st == BQ28Z_ERR_I2C_TIMEOUT) {
        slot->mux->active_mask = 0u;
    }
    return st;
}

static inline bq28z_status_t bq28z_i2c_mux_write_read(void *user_ctx, uint8_t addr7,
                                                      const uint8_t *tx, size_t tx_len,
                                                      uint8_t *rx, size_t rx_len) {
    bq28z_i2c_mux_slot_t *slot = (bq28z_i2c_mux_slot_t *)user_ctx;
    bq28z_status_t st;
    if (!slot || !slot->mux || !slot->mux->bus_write_read) { return BQ28Z_ERR_INVALID_ARG; }
    st = bq28z_i2c_mux_select_internal(slot);
    if (st != BQ28Z_OK) { return st; }
    st = slot->mux->bus_write_read(slot->mux->bus_ctx, addr7, tx, tx_len, rx, rx_len);
    if (st == BQ28Z_ERR_I2C_BUS || st == BQ28Z_ERR_I2C_TIMEOUT) {
        slot->mux->active_mask = 0u;
    }
    return st;
}

static inline bq28z_status_t bq28z_i2c_mux_recover(void *user_ctx) {
    bq28z_i2c_mux_slot_t *slot = (bq28z_i2c_mux_slot_t *)user_ctx;
    if (!slot || !slot->mux) { return BQ28Z_ERR_INVALID_ARG; }
    slot->mux->active_mask = 0u;
    if (!slot->mux->bus_recover) { return BQ28Z_OK; }
    return slot->mux->bus_recover(slot->mux->bus_ctx);
}

#ifdef __cplusplus
}
#endif

#endif
