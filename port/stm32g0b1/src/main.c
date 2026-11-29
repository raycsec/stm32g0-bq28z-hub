#include "bq28z/bq28z.h"
#include "i2c_hw_stm32g0.h"
#include "i2c_sw_bitbang.h"
#include "usb_cdc_service.h"

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"
#include "usbd_cdc_if.h"

static I2C_HandleTypeDef g_hi2c2;
static bq28z_hw_i2c_stm32g0_t g_hw_i2c;
static bq28z_sw_i2c_t g_sw_i2c;
static bq28z_ctx_t g_gauge;
static usb_cdc_service_t g_cdc_svc;

static uint32_t board_get_tick_ms(void *ctx) { (void)ctx; return HAL_GetTick(); }
static void board_pres_set(void *ctx, bool assert_low) {
    (void)ctx;
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, assert_low ? GPIO_PIN_RESET : GPIO_PIN_SET);
}
static bool board_pres_is_asserted(void *ctx) {
    (void)ctx;
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_RESET;
}
static bool board_power_is_safe(void *ctx) {
    (void)ctx;
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_1) == GPIO_PIN_SET;
}

static size_t cdc_tx_nonblocking(void *io_ctx, const uint8_t *data, size_t len) {
    (void)io_ctx;
    return (CDC_Transmit_FS((uint8_t *)data, (uint16_t)len) == USBD_OK) ? len : 0u;
}

void app_usb_cdc_rx_callback(const uint8_t *buf, uint32_t len) {
    (void)usb_cdc_service_rx_isr(&g_cdc_svc, buf, (size_t)len);
}

void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c == &g_hi2c2) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); }
}
void HAL_I2C_MasterRxCpltCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c == &g_hi2c2) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); }
}
void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c == &g_hi2c2) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); }
}
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c == &g_hi2c2) { bq28z_hw_i2c_on_dma_error(&g_hw_i2c, BQ28Z_ERR_I2C_BUS); }
}

int main(void) {
    bq28z_hal_t hal = {0};

    HAL_Init();
    usb_cdc_clock_init_hsi48_crs();
#if BQ28Z_USE_HW_CRC
    __HAL_RCC_CRC_CLK_ENABLE();
#endif

    g_hi2c2.Instance = I2C2;
    g_hw_i2c.hi2c = &g_hi2c2;
    g_hw_i2c.scl_port = GPIOB;
    g_hw_i2c.scl_pin = GPIO_PIN_10;
    g_hw_i2c.sda_port = GPIOB;
    g_hw_i2c.sda_pin = GPIO_PIN_11;
    g_hw_i2c.timeout_ms = STM32G0_I2C_TIMEOUT_MS;
    (void)bq28z_hw_i2c_init(&g_hw_i2c);

    hal.i2c_write = bq28z_hw_i2c_write;
    hal.i2c_read = bq28z_hw_i2c_read;
    hal.i2c_write_read = bq28z_hw_i2c_write_read;
    hal.i2c_poll = bq28z_hw_i2c_poll;
    hal.i2c_bus_recover = bq28z_hw_i2c_recover;
    hal.get_tick_ms = board_get_tick_ms;
    hal.pres_set = board_pres_set;
    hal.pres_is_asserted = board_pres_is_asserted;
    hal.power_is_safe = board_power_is_safe;
    hal.user_ctx = &g_hw_i2c;

    (void)bq28z_init(&g_gauge, &hal, bq28z_profile_bq28z610_v017());
    usb_cdc_service_init(&g_cdc_svc, &g_gauge, cdc_tx_nonblocking, NULL);

    for (;;) {
        usb_cdc_service_poll(&g_cdc_svc);
        (void)bq28z_poll(&g_gauge, HAL_GetTick());
    }
}
#endif
