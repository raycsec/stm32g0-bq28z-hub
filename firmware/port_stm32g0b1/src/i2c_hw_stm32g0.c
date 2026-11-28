#include "i2c_hw_stm32g0.h"

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"

static bq28z_status_t map_hal_status(HAL_StatusTypeDef st, I2C_HandleTypeDef *hi2c) {
    if (st == HAL_OK) {
        return BQ28Z_OK;
    }
    if (st == HAL_TIMEOUT) {
        return BQ28Z_ERR_I2C_TIMEOUT;
    }
    uint32_t err = HAL_I2C_GetError(hi2c);
    if (err & HAL_I2C_ERROR_AF) {
        return BQ28Z_ERR_I2C_NACK;
    }
    if (err & (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_ARLO)) {
        return BQ28Z_ERR_I2C_BUS;
    }
    return BQ28Z_ERR_I2C_TIMEOUT;
}

bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus) {
    I2C_HandleTypeDef *hi2c;
    if (!bus || !bus->hi2c) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bus->timeout_ms < STM32G0_I2C_TIMEOUT_MS) {
        bus->timeout_ms = STM32G0_I2C_TIMEOUT_MS;
    }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    hi2c->Init.Timing           = STM32G0_I2C_TIMING_48MHZ_100KHZ;
    hi2c->Init.OwnAddress1      = 0u;
    hi2c->Init.AddressingMode   = I2C_ADDRESSINGMODE_7BIT;
    hi2c->Init.DualAddressMode  = I2C_DUALADDRESS_DISABLE;
    hi2c->Init.GeneralCallMode  = I2C_GENERALCALL_DISABLE;
    /* Keep target-mode clock stretching enabled per RM0444 Sec 32.4.8 */
    hi2c->Init.NoStretchMode    = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(hi2c) != HAL_OK) {
        return BQ28Z_ERR_I2C_BUS;
    }
    if (HAL_I2CEx_ConfigAnalogFilter(hi2c, I2C_ANALOGFILTER_ENABLE) != HAL_OK) {
        return BQ28Z_ERR_I2C_BUS;
    }
    /* Enable hardware clock-low timeout >= 500 ms in I2C_TIMEOUTR */
    hi2c->Instance->TIMEOUTR = 0u;
    hi2c->Instance->TIMEOUTR = I2C_TIMEOUTR_TIMOUTEN | (0x0FFFu & I2C_TIMEOUTR_TIMEOUTA);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_hw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    HAL_StatusTypeDef st;
    if (!bus || !bus->hi2c || (!tx && tx_len > 0u)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    st = HAL_I2C_Master_Transmit(hi2c, (uint16_t)(addr7 << 1u),
                                 (uint8_t *)tx, (uint16_t)tx_len, bus->timeout_ms);
    return map_hal_status(st, hi2c);
}

bq28z_status_t bq28z_hw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    HAL_StatusTypeDef st;
    if (!bus || !bus->hi2c || !rx || rx_len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    st = HAL_I2C_Master_Receive(hi2c, (uint16_t)(addr7 << 1u),
                                rx, (uint16_t)rx_len, bus->timeout_ms);
    return map_hal_status(st, hi2c);
}

bq28z_status_t bq28z_hw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    HAL_StatusTypeDef st;
    if (!bus || !bus->hi2c || !tx || tx_len == 0u || !rx || rx_len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    if (tx_len == 1u) {
        st = HAL_I2C_Mem_Read(hi2c, (uint16_t)(addr7 << 1u), tx[0],
                              I2C_MEMADD_SIZE_8BIT, rx, (uint16_t)rx_len, bus->timeout_ms);
        return map_hal_status(st, hi2c);
    }
    st = HAL_I2C_Master_Transmit(hi2c, (uint16_t)(addr7 << 1u),
                                 (uint8_t *)tx, (uint16_t)tx_len, bus->timeout_ms);
    if (st != HAL_OK) {
        return map_hal_status(st, hi2c);
    }
    st = HAL_I2C_Master_Receive(hi2c, (uint16_t)(addr7 << 1u),
                                rx, (uint16_t)rx_len, bus->timeout_ms);
    return map_hal_status(st, hi2c);
}

bq28z_status_t bq28z_hw_i2c_recover(void *user_ctx) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    GPIO_InitTypeDef gpio = {0};

    if (!bus || !bus->hi2c || !bus->scl_port || !bus->sda_port) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    (void)HAL_I2C_DeInit(hi2c);

    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = bus->scl_pin;
    HAL_GPIO_Init((GPIO_TypeDef *)bus->scl_port, &gpio);
    gpio.Pin = bus->sda_pin;
    HAL_GPIO_Init((GPIO_TypeDef *)bus->sda_port, &gpio);

    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_SET);
    for (uint8_t i = 0u; i < 9u; ++i) {
        HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_RESET);
        HAL_Delay(1u);
        HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_SET);
        HAL_Delay(1u);
        if (HAL_GPIO_ReadPin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin) == GPIO_PIN_SET) {
            break;
        }
    }
    /* Generate STOP condition */
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_RESET);
    HAL_Delay(1u);
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_SET);
    HAL_Delay(1u);
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_SET);
    HAL_Delay(1u);

    return bq28z_hw_i2c_init(bus);
}
#else
/* Host compilation guard: hardware I2C requires STM32G0B1xx HAL */
bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus) {
    return bus ? BQ28Z_ERR_UNSUPPORTED : BQ28Z_ERR_INVALID_ARG;
}
bq28z_status_t bq28z_hw_i2c_write(void *u, uint8_t a, const uint8_t *t, size_t n) {
    (void)u; (void)a; (void)t; (void)n;
    return BQ28Z_ERR_UNSUPPORTED;
}
bq28z_status_t bq28z_hw_i2c_read(void *u, uint8_t a, uint8_t *r, size_t n) {
    (void)u; (void)a; (void)r; (void)n;
    return BQ28Z_ERR_UNSUPPORTED;
}
bq28z_status_t bq28z_hw_i2c_write_read(void *u, uint8_t a, const uint8_t *t, size_t tn,
                                       uint8_t *r, size_t rn) {
    (void)u; (void)a; (void)t; (void)tn; (void)r; (void)rn;
    return BQ28Z_ERR_UNSUPPORTED;
}
bq28z_status_t bq28z_hw_i2c_recover(void *u) {
    (void)u;
    return BQ28Z_ERR_UNSUPPORTED;
}
#endif
