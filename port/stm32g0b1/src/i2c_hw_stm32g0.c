#include "i2c_hw_stm32g0.h"
#include <string.h>

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"

static bq28z_status_t map_hal_err(I2C_HandleTypeDef *hi2c) {
    uint32_t err = HAL_I2C_GetError(hi2c);
    if (err & HAL_I2C_ERROR_AF) { return BQ28Z_ERR_I2C_NACK; }
    if (err & (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_ARLO)) { return BQ28Z_ERR_I2C_BUS; }
    return BQ28Z_ERR_I2C_TIMEOUT;
}

#if BQ28Z_PROVIDE_I2C_MSP
extern void bq28z_i2c_msp_link_anchor(void);
#endif

static void hw_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len > 0u) { *p++ = 0u; len--; }
}

static uint32_t calc_hw_timeouta(uint32_t i2c_clk_hz, uint32_t timeout_ms) {
    /* RM0444 Sec 32.9.6: t_TIMEOUT = (TIMEOUTA + 1) * 2048 * t_I2CCLK
     * Max TIMEOUTA = 0x0FFF (~524.28 ms @ 16 MHz HSI16); longer timeouts use HAL_GetTick(). */
    uint64_t ticks = ((uint64_t)i2c_clk_hz * (uint64_t)timeout_ms) / 2048000ULL;
    if (ticks == 0u) { return 0u; }
    if (ticks > 0x1000u) { return 0x0FFFu; }
    return (uint32_t)(ticks - 1u);
}

void bq28z_hw_i2c_set_yield(bq28z_hw_i2c_stm32g0_t *bus,
                            bq28z_hw_i2c_yield_fn_t fn, void *ctx) {
    if (!bus) { return; }
    bus->wait_yield = fn;
    bus->wait_yield_ctx = ctx;
}

static bq28z_status_t wait_dma_done(bq28z_hw_i2c_stm32g0_t *bus) {
    bq28z_status_t st;
    do {
        st = bq28z_hw_i2c_poll(bus);
        if (st == BQ28Z_IN_PROGRESS) {
            if (bus->wait_yield) {
                /* Co-operative superloop mode: keep USB-PD/UCPD responsive without WFI stall */
                bus->wait_yield(bus->wait_yield_ctx);
            } else {
                /* Low-power standalone mode: ARMv6-M race-free WFI */
                __disable_irq();
                if (bus->dma_state == 1u) {
                    __DSB();
                    __WFI();
                }
                __enable_irq();
            }
        }
    } while (st == BQ28Z_IN_PROGRESS);
    return st;
}

void bq28z_hw_i2c_on_dma_complete(bq28z_hw_i2c_stm32g0_t *bus) {
    if (!bus || bus->dma_state != 1u) { return; }
    if (bus->seq_rx_buf && bus->seq_rx_len > 0u) {
        I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)bus->hi2c;
        uint8_t *rx = bus->seq_rx_buf;
        uint16_t rx_len = bus->seq_rx_len;
        bus->seq_rx_buf = NULL;
        bus->seq_rx_len = 0u;
        if (HAL_I2C_Master_Seq_Receive_DMA(hi2c, (uint16_t)(bus->seq_addr7 << 1u),
                                           rx, rx_len, I2C_LAST_FRAME) != HAL_OK) {
            bus->dma_err = (int8_t)map_hal_err(hi2c);
            __DMB();
            bus->dma_state = 3u;
        }
        return;
    }
    bus->dma_err = 0;
    __DMB();
    bus->dma_state = 2u;
}

void bq28z_hw_i2c_on_dma_error(bq28z_hw_i2c_stm32g0_t *bus, bq28z_status_t err) {
    if (!bus || bus->dma_state != 1u) { return; }
    bus->seq_rx_buf = NULL;
    bus->seq_rx_len = 0u;
    bus->dma_err = (int8_t)err;
    __DMB();
    bus->dma_state = 3u;
}

bq28z_status_t bq28z_hw_i2c_poll(void *user_ctx) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    uint8_t state;
    if (!bus) { return BQ28Z_ERR_INVALID_ARG; }
    state = bus->dma_state;
    if (state == 0u) { return BQ28Z_OK; }
    if (state == 2u) {
        __DMB();
        bus->dma_state = 0u;
        return BQ28Z_OK;
    }
    if (state == 3u) {
        bq28z_status_t st;
        __DMB();
        st = (bq28z_status_t)bus->dma_err;
        bus->dma_state = 0u;
        if (st == BQ28Z_ERR_I2C_TIMEOUT) {
            I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)bus->hi2c;
            (void)HAL_I2C_DeInit(hi2c);
            (void)bq28z_hw_i2c_init(bus);
        }
        return st;
    }
    if ((HAL_GetTick() - bus->xfer_start_ms) >= bus->timeout_ms) {
        I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)bus->hi2c;
        /* Quiesce I2C peripheral & software state atomically before DeInit */
        __disable_irq();
        if (hi2c) {
            if (hi2c->Instance) { hi2c->Instance->CR1 = 0u; }
            if (hi2c->hdmatx && hi2c->hdmatx->Instance) { hi2c->hdmatx->Instance->CCR = 0u; }
            if (hi2c->hdmarx && hi2c->hdmarx->Instance) { hi2c->hdmarx->Instance->CCR = 0u; }
        }
        if (bus->dma_state == 1u) {
            bus->seq_rx_buf = NULL;
            bus->seq_rx_len = 0u;
            bus->dma_state = 0u;
        }
        __enable_irq();
        (void)HAL_I2C_DeInit(hi2c);
        (void)bq28z_hw_i2c_init(bus);
        return BQ28Z_ERR_I2C_TIMEOUT;
    }
    return BQ28Z_IN_PROGRESS;
}

bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus) {
    I2C_HandleTypeDef *hi2c;
    uint32_t timeouta;
    if (!bus || !bus->hi2c) { return BQ28Z_ERR_INVALID_ARG; }
    if (bus->timeout_ms < STM32G0_I2C_TIMEOUT_MS) { bus->timeout_ms = STM32G0_I2C_TIMEOUT_MS; }
    bus->dma_state = 0u;
    bus->dma_err = 0;
    bus->seq_rx_buf = NULL;
    bus->seq_rx_len = 0u;
    bus->active_addr7 = 0u;
#if BQ28Z_PROVIDE_I2C_MSP
    bq28z_i2c_msp_link_anchor();
#endif
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    if (hi2c->Init.Timing == 0u) {
        hi2c->Init.Timing      = STM32G0_I2C_TIMING_100KHZ;
    }
    hi2c->Init.OwnAddress1     = 0u;
    hi2c->Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
    hi2c->Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c->Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c->Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(hi2c) != HAL_OK) { return BQ28Z_ERR_I2C_BUS; }
    if (HAL_I2CEx_ConfigAnalogFilter(hi2c, I2C_ANALOGFILTER_ENABLE) != HAL_OK) {
        return BQ28Z_ERR_I2C_BUS;
    }
    /* RM0444: clear TIMOUTEN before writing TIMEOUTA (hardware <=524.3 ms + 500 ms SW watchdog) */
    timeouta = calc_hw_timeouta(STM32G0_I2C_CLK_HZ, STM32G0_I2C_HW_TIMEOUT_MS);
    hi2c->Instance->TIMEOUTR = 0u;
    hi2c->Instance->TIMEOUTR = (timeouta << I2C_TIMEOUTR_TIMEOUTA_Pos) & I2C_TIMEOUTR_TIMEOUTA;
#if BQ28Z_PROVIDE_I2C_IRQ_HANDLERS
    hi2c->Instance->TIMEOUTR |= I2C_TIMEOUTR_TIMOUTEN;
#endif
    return BQ28Z_OK;
}

bq28z_status_t bq28z_hw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    if (!bus || !bus->hi2c || !tx || tx_len == 0u || tx_len > sizeof(bus->dma_tx_buf)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bus->dma_state != 0u) { return BQ28Z_ERR_BUSY; }
    memcpy(bus->dma_tx_buf, tx, tx_len);
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    bus->seq_rx_buf = NULL;
    bus->seq_rx_len = 0u;
    bus->active_addr7 = addr7;
    bus->dma_state = 1u;
    bus->xfer_start_ms = HAL_GetTick();
    hi2c->Instance->ICR = I2C_ICR_TIMOUTCF;
    if (HAL_I2C_Master_Transmit_DMA(hi2c, (uint16_t)(addr7 << 1u),
                                    bus->dma_tx_buf, (uint16_t)tx_len) != HAL_OK) {
        bus->dma_state = 0u;
        hw_secure_zero(bus->dma_tx_buf, tx_len);
        return map_hal_err(hi2c);
    }
    {
        bq28z_status_t st = wait_dma_done(bus);
        hw_secure_zero(bus->dma_tx_buf, tx_len);
        return st;
    }
}

bq28z_status_t bq28z_hw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    if (!bus || !bus->hi2c || !rx || rx_len == 0u || rx_len > 0xFFFFu) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bus->dma_state != 0u) { return BQ28Z_ERR_BUSY; }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    bus->seq_rx_buf = NULL;
    bus->seq_rx_len = 0u;
    bus->active_addr7 = addr7;
    bus->dma_state = 1u;
    bus->xfer_start_ms = HAL_GetTick();
    hi2c->Instance->ICR = I2C_ICR_TIMOUTCF;
    if (HAL_I2C_Master_Receive_DMA(hi2c, (uint16_t)(addr7 << 1u),
                                   rx, (uint16_t)rx_len) != HAL_OK) {
        bus->dma_state = 0u;
        return map_hal_err(hi2c);
    }
    return wait_dma_done(bus);
}

bq28z_status_t bq28z_hw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    if (!bus || !bus->hi2c || !tx || tx_len == 0u || tx_len > sizeof(bus->dma_tx_buf) ||
        !rx || rx_len == 0u || rx_len > 0xFFFFu) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    if (bus->dma_state != 0u) { return BQ28Z_ERR_BUSY; }
    memcpy(bus->dma_tx_buf, tx, tx_len);
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    bus->active_addr7 = addr7;
    bus->dma_state = 1u;
    bus->xfer_start_ms = HAL_GetTick();
    if (tx_len == 1u) {
        bus->seq_rx_buf = NULL;
        bus->seq_rx_len = 0u;
        hi2c->Instance->ICR = I2C_ICR_TIMOUTCF;
        if (HAL_I2C_Mem_Read_DMA(hi2c, (uint16_t)(addr7 << 1u), bus->dma_tx_buf[0],
                                 I2C_MEMADD_SIZE_8BIT, rx, (uint16_t)rx_len) != HAL_OK) {
            bus->dma_state = 0u;
            hw_secure_zero(bus->dma_tx_buf, tx_len);
            return map_hal_err(hi2c);
        }
        {
            bq28z_status_t st = wait_dma_done(bus);
            hw_secure_zero(bus->dma_tx_buf, tx_len);
            return st;
        }
    }
    bus->seq_rx_buf = rx;
    bus->seq_rx_len = (uint16_t)rx_len;
    bus->seq_addr7 = addr7;
    __DMB();
    hi2c->Instance->ICR = I2C_ICR_TIMOUTCF;
    if (HAL_I2C_Master_Seq_Transmit_DMA(hi2c, (uint16_t)(addr7 << 1u),
                                        bus->dma_tx_buf, (uint16_t)tx_len,
                                        I2C_FIRST_FRAME) != HAL_OK) {
        bus->seq_rx_buf = NULL;
        bus->seq_rx_len = 0u;
        bus->dma_state = 0u;
        hw_secure_zero(bus->dma_tx_buf, tx_len);
        return map_hal_err(hi2c);
    }
    {
        bq28z_status_t st = wait_dma_done(bus);
        hw_secure_zero(bus->dma_tx_buf, tx_len);
        return st;
    }
}

bq28z_status_t bq28z_hw_i2c_recover(void *user_ctx) {
    bq28z_hw_i2c_stm32g0_t *bus = (bq28z_hw_i2c_stm32g0_t *)user_ctx;
    I2C_HandleTypeDef *hi2c;
    GPIO_InitTypeDef gpio = {0};
    if (!bus || !bus->hi2c || !bus->scl_port || !bus->sda_port) { return BQ28Z_ERR_INVALID_ARG; }
    hi2c = (I2C_HandleTypeDef *)bus->hi2c;
    __disable_irq();
    bus->seq_rx_buf = NULL;
    bus->seq_rx_len = 0u;
    bus->dma_state = 0u;
    __enable_irq();
    (void)HAL_I2C_DeInit(hi2c);

    /* Pre-latch ODR=1 before switching to OUTPUT_OD to prevent low glitch */
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_SET);
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = bus->scl_pin;
    HAL_GPIO_Init((GPIO_TypeDef *)bus->scl_port, &gpio);
    gpio.Pin = bus->sda_pin;
    HAL_GPIO_Init((GPIO_TypeDef *)bus->sda_port, &gpio);

    for (uint8_t i = 0u; i < 9u; ++i) {
        HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_RESET);
        for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
        HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_SET);
        for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
        if (HAL_GPIO_ReadPin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin) == GPIO_PIN_SET) { break; }
    }
    /* Pull SCL low before SDA low to emit a clean STOP without an extra START */
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_RESET);
    for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_RESET);
    for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin, GPIO_PIN_SET);
    for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
    HAL_GPIO_WritePin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin, GPIO_PIN_SET);
    for (volatile uint32_t d = 0u; d < 240u; ++d) { __NOP(); }
    {
        bool lines_high =
            (HAL_GPIO_ReadPin((GPIO_TypeDef *)bus->scl_port, bus->scl_pin) == GPIO_PIN_SET) &&
            (HAL_GPIO_ReadPin((GPIO_TypeDef *)bus->sda_port, bus->sda_pin) == GPIO_PIN_SET);
        bq28z_status_t init_st = bq28z_hw_i2c_init(bus);
        if (init_st != BQ28Z_OK) { return init_st; }
        return lines_high ? BQ28Z_OK : BQ28Z_ERR_I2C_BUS;
    }
}
#else
void bq28z_hw_i2c_set_yield(bq28z_hw_i2c_stm32g0_t *bus,
                            bq28z_hw_i2c_yield_fn_t fn, void *ctx) {
    if (!bus) { return; }
    bus->wait_yield = fn;
    bus->wait_yield_ctx = ctx;
}
void bq28z_hw_i2c_on_dma_complete(bq28z_hw_i2c_stm32g0_t *bus) { (void)bus; }
void bq28z_hw_i2c_on_dma_error(bq28z_hw_i2c_stm32g0_t *bus, bq28z_status_t err) { (void)bus; (void)err; }
bq28z_status_t bq28z_hw_i2c_poll(void *u) { (void)u; return BQ28Z_OK; }
bq28z_status_t bq28z_hw_i2c_init(bq28z_hw_i2c_stm32g0_t *bus) { return bus ? BQ28Z_ERR_UNSUPPORTED : BQ28Z_ERR_INVALID_ARG; }
bq28z_status_t bq28z_hw_i2c_write(void *u, uint8_t a, const uint8_t *t, size_t n) { (void)u; (void)a; (void)t; (void)n; return BQ28Z_ERR_UNSUPPORTED; }
bq28z_status_t bq28z_hw_i2c_read(void *u, uint8_t a, uint8_t *r, size_t n) { (void)u; (void)a; (void)r; (void)n; return BQ28Z_ERR_UNSUPPORTED; }
bq28z_status_t bq28z_hw_i2c_write_read(void *u, uint8_t a, const uint8_t *t, size_t tn, uint8_t *r, size_t rn) { (void)u; (void)a; (void)t; (void)tn; (void)r; (void)rn; return BQ28Z_ERR_UNSUPPORTED; }
bq28z_status_t bq28z_hw_i2c_recover(void *u) { (void)u; return BQ28Z_ERR_UNSUPPORTED; }
#endif
