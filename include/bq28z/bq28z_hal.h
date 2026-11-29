#ifndef BQ28Z_HAL_H
#define BQ28Z_HAL_H

#include "bq28z_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bq28z_status_t (*i2c_write)(void *user_ctx, uint8_t addr7,
                                const uint8_t *tx, size_t tx_len);
    bq28z_status_t (*i2c_read)(void *user_ctx, uint8_t addr7,
                               uint8_t *rx, size_t rx_len);
    bq28z_status_t (*i2c_write_read)(void *user_ctx, uint8_t addr7,
                                     const uint8_t *tx, size_t tx_len,
                                     uint8_t *rx, size_t rx_len);
    bq28z_status_t (*i2c_bus_recover)(void *user_ctx);
    /* Optional non-blocking poll hook for DMA/IRQ I2C backends */
    bq28z_status_t (*i2c_poll)(void *user_ctx);
    /* Optional cooperative yield callback when sync wrapper advances ticks */
    void (*yield)(void *user_ctx);
    void (*delay_ms)(void *user_ctx, uint32_t ms);
    uint32_t (*get_tick_ms)(void *user_ctx);
    void (*pres_set)(void *user_ctx, bool assert_low);
    bool (*pres_is_asserted)(void *user_ctx);
    bool (*power_is_safe)(void *user_ctx);
    bool (*bus_is_healthy)(void *user_ctx);
    void *user_ctx;
} bq28z_hal_t;

#ifdef __cplusplus
}
#endif

#endif
