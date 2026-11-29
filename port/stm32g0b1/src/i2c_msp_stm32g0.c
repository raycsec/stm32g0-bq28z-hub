#include "bq28z/bq28z_config.h"
#include "stm32g0_board_cfg.h"
#include <stddef.h>

#if defined(STM32G0B1xx) && BQ28Z_ENABLE_I2C_HW && BQ28Z_PROVIDE_I2C_MSP
#include "stm32g0xx_hal.h"

static DMA_HandleTypeDef g_hdma_i2c_tx;
static DMA_HandleTypeDef g_hdma_i2c_rx;
static I2C_HandleTypeDef * volatile g_active_hi2c = NULL;

/* Strong link anchor so GNU ld pulls this object out of libbq28z_i2c_hw.a */
void bq28z_i2c_msp_link_anchor(void);
void bq28z_i2c_msp_link_anchor(void) {
}

void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c) {
    GPIO_InitTypeDef gpio = {0};
    if (!hi2c || hi2c->Instance != STM32G0_I2C_INSTANCE) {
        return;
    }
    {
        RCC_PeriphCLKInitTypeDef pclk = {0};
        pclk.PeriphClockSelection = STM32G0_I2C_PERIPH_CLK_SEL;
        pclk.STM32G0_I2C_CLK_SOURCE_FIELD = STM32G0_I2C_CLK_SOURCE;
        (void)HAL_RCCEx_PeriphCLKConfig(&pclk);
    }
    STM32G0_I2C_GPIO_CLK_ENABLE();
    STM32G0_I2C_CLK_ENABLE();
    STM32G0_I2C_DMA_CLK_ENABLE();

    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = STM32G0_I2C_GPIO_AF;
    gpio.Pin = STM32G0_I2C_SCL_PIN;
    HAL_GPIO_Init(STM32G0_I2C_SCL_PORT, &gpio);
    gpio.Pin = STM32G0_I2C_SDA_PIN;
    HAL_GPIO_Init(STM32G0_I2C_SDA_PORT, &gpio);

    g_hdma_i2c_tx.Instance = STM32G0_I2C_TX_DMA_CH;
    g_hdma_i2c_tx.Init.Request = STM32G0_I2C_TX_DMA_REQ;
    g_hdma_i2c_tx.Init.Direction = DMA_MEMORY_TO_PERIPH;
    g_hdma_i2c_tx.Init.PeriphInc = DMA_PINC_DISABLE;
    g_hdma_i2c_tx.Init.MemInc = DMA_MINC_ENABLE;
    g_hdma_i2c_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    g_hdma_i2c_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    g_hdma_i2c_tx.Init.Mode = DMA_NORMAL;
    g_hdma_i2c_tx.Init.Priority = DMA_PRIORITY_MEDIUM;
    (void)HAL_DMA_Init(&g_hdma_i2c_tx);
    __HAL_LINKDMA(hi2c, hdmatx, g_hdma_i2c_tx);

    g_hdma_i2c_rx.Instance = STM32G0_I2C_RX_DMA_CH;
    g_hdma_i2c_rx.Init.Request = STM32G0_I2C_RX_DMA_REQ;
    g_hdma_i2c_rx.Init.Direction = DMA_PERIPH_TO_MEMORY;
    g_hdma_i2c_rx.Init.PeriphInc = DMA_PINC_DISABLE;
    g_hdma_i2c_rx.Init.MemInc = DMA_MINC_ENABLE;
    g_hdma_i2c_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    g_hdma_i2c_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    g_hdma_i2c_rx.Init.Mode = DMA_NORMAL;
    g_hdma_i2c_rx.Init.Priority = DMA_PRIORITY_MEDIUM;
    (void)HAL_DMA_Init(&g_hdma_i2c_rx);
    __HAL_LINKDMA(hi2c, hdmarx, g_hdma_i2c_rx);

    /* Publish active handle only after clocks, GPIO, and DMA handles are fully initialized */
    g_active_hi2c = hi2c;
    __DSB();

    HAL_NVIC_SetPriority(STM32G0_I2C_IRQn, 1u, 0u);
    HAL_NVIC_EnableIRQ(STM32G0_I2C_IRQn);
    HAL_NVIC_SetPriority(STM32G0_I2C_DMA_IRQn, 1u, 0u);
    HAL_NVIC_EnableIRQ(STM32G0_I2C_DMA_IRQn);
}

void HAL_I2C_MspDeInit(I2C_HandleTypeDef *hi2c) {
    if (!hi2c || hi2c->Instance != STM32G0_I2C_INSTANCE) {
        return;
    }
    /* Atomically quiesce I2C CR1, DMA channels, and detach g_active_hi2c under IRQ lock */
    __disable_irq();
    hi2c->Instance->CR1 = 0u;
    if (hi2c->hdmatx && hi2c->hdmatx->Instance) { hi2c->hdmatx->Instance->CCR = 0u; }
    if (hi2c->hdmarx && hi2c->hdmarx->Instance) { hi2c->hdmarx->Instance->CCR = 0u; }
    g_active_hi2c = NULL;
    __DSB();
    __enable_irq();
    if (hi2c->hdmatx) {
        (void)HAL_DMA_DeInit(hi2c->hdmatx);
    }
    if (hi2c->hdmarx) {
        (void)HAL_DMA_DeInit(hi2c->hdmarx);
    }

    HAL_GPIO_DeInit(STM32G0_I2C_SCL_PORT, STM32G0_I2C_SCL_PIN);
    HAL_GPIO_DeInit(STM32G0_I2C_SDA_PORT, STM32G0_I2C_SDA_PIN);
    STM32G0_I2C_CLK_DISABLE();
}

#if BQ28Z_PROVIDE_I2C_IRQ_HANDLERS
void STM32G0_I2C_IRQ_HANDLER(void);
void STM32G0_I2C_IRQ_HANDLER(void) {
    I2C_HandleTypeDef *hi2c = g_active_hi2c;
    if (hi2c) {
        /* HAL_I2C_ER_IRQHandler does not clear ISR.TIMEOUT; clear it explicitly to prevent IRQ storm */
        if ((hi2c->Instance->CR1 & I2C_CR1_ERRIE) != 0u &&
            (hi2c->Instance->ISR & I2C_ISR_TIMEOUT) != 0u) {
            hi2c->Instance->ICR = I2C_ICR_TIMOUTCF;
            hi2c->Instance->CR1 &= ~(uint32_t)(I2C_CR1_PE | I2C_CR1_ERRIE | I2C_CR1_TCIE |
                                               I2C_CR1_STOPIE | I2C_CR1_NACKIE |
                                               I2C_CR1_TXDMAEN | I2C_CR1_RXDMAEN);
            hi2c->ErrorCode |= HAL_I2C_ERROR_TIMEOUT;
            HAL_I2C_ErrorCallback(hi2c);
            return;
        }
        HAL_I2C_EV_IRQHandler(hi2c);
        HAL_I2C_ER_IRQHandler(hi2c);
    }
}

void STM32G0_I2C_DMA_IRQ_HANDLER(void);
void STM32G0_I2C_DMA_IRQ_HANDLER(void) {
    I2C_HandleTypeDef *hi2c = g_active_hi2c;
    if (hi2c) {
        if (hi2c->hdmatx) {
            HAL_DMA_IRQHandler(hi2c->hdmatx);
        }
        if (hi2c->hdmarx) {
            HAL_DMA_IRQHandler(hi2c->hdmarx);
        }
    }
}
#endif
#else
typedef int bq28z_i2c_msp_stm32g0_tu_t;
#endif
