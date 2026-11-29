#ifndef I2C_SW_BITBANG_H
#define I2C_SW_BITBANG_H

#include "bq28z/bq28z_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*scl_set)(void *ctx, bool high);
    bool (*scl_read)(void *ctx);
    void (*sda_set)(void *ctx, bool high);
    bool (*sda_read)(void *ctx);
    void (*delay_us)(void *ctx, uint32_t us);
    void *ctx;
} bq28z_sw_i2c_gpio_t;

typedef struct {
    bq28z_sw_i2c_gpio_t gpio;
    uint32_t            half_period_us;    /* 5 us -> 100 kHz */
    uint32_t            stretch_timeout_us;
} bq28z_sw_i2c_t;

bq28z_status_t bq28z_sw_i2c_init(bq28z_sw_i2c_t *bus, const bq28z_sw_i2c_gpio_t *gpio,
                                 uint32_t half_period_us, uint32_t stretch_timeout_us);
bq28z_status_t bq28z_sw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len);
bq28z_status_t bq28z_sw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_sw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_sw_i2c_recover(void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif
