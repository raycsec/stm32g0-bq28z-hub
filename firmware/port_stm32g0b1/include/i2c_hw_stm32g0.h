#ifndef I2C_HW_STM32G0_H
#define I2C_HW_STM32G0_H

#include "bq28z_hal.h"
#include "stm32g0_board_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void    *hi2c;        /* I2C_HandleTypeDef* on STM32 HAL */
    void    *scl_port;    /* GPIO_TypeDef* for 9-clock bus recovery */
    uint16_t scl_pin;
    void    *sda_port;    /* GPIO_TypeDef* for 9-clock bus recovery */
    uint16_t sda_pin;
    uint32_t timeout_ms;
} bq28z_hw_i2c_stm32g0_t;

bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus);
bq28z_status_t bq28z_hw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len);
bq28z_status_t bq28z_hw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_hw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_hw_i2c_recover(void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif
