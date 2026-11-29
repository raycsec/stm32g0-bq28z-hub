#ifndef I2C_HW_STM32G0_H
#define I2C_HW_STM32G0_H

#include "bq28z/bq28z_hal.h"
#include "stm32g0_board_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BQ28Z_HW_I2C_TX_BUF_SIZE 40u

typedef void (*bq28z_hw_i2c_yield_fn_t)(void *ctx);

typedef struct {
    void                   *hi2c;           /* I2C_HandleTypeDef* (I2C1/I2C2/I2C3) */
    bq28z_hw_i2c_yield_fn_t wait_yield;     /* Optional co-operative superloop hook (e.g. USB-PD poll) */
    void                   *wait_yield_ctx;
    void               *scl_port;   /* GPIO_TypeDef* for 9-clock bus recovery */
    void               *sda_port;   /* GPIO_TypeDef* for 9-clock bus recovery */
    uint8_t * volatile  seq_rx_buf; /* 2nd-phase DMA RX buffer for tx_len > 1 write_read */
    uint32_t            timeout_ms;
    uint32_t            xfer_start_ms;
    uint16_t            scl_pin;
    uint16_t            sda_pin;
    volatile uint16_t   seq_rx_len;
    uint8_t             seq_addr7;
    uint8_t             active_addr7;
    volatile uint8_t    dma_state;  /* 0=idle, 1=busy, 2=done, 3=error */
    volatile int8_t     dma_err;
    uint8_t             dma_tx_buf[BQ28Z_HW_I2C_TX_BUF_SIZE];
} bq28z_hw_i2c_stm32g0_t;

bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus);
void bq28z_hw_i2c_set_yield(bq28z_hw_i2c_stm32g0_t *bus,
                            bq28z_hw_i2c_yield_fn_t fn, void *ctx);
bq28z_status_t bq28z_hw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len);
bq28z_status_t bq28z_hw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_hw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len);
bq28z_status_t bq28z_hw_i2c_poll(void *user_ctx);
bq28z_status_t bq28z_hw_i2c_recover(void *user_ctx);
void bq28z_hw_i2c_on_dma_complete(bq28z_hw_i2c_stm32g0_t *bus);
void bq28z_hw_i2c_on_dma_error(bq28z_hw_i2c_stm32g0_t *bus, bq28z_status_t err);

#ifdef __cplusplus
}
#endif

#endif
