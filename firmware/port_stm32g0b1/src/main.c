#include "bq28z.h"
#include "i2c_hw_stm32g0.h"
#include "i2c_sw_bitbang.h"
#include "usb_cdc_service.h"

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"
#include "usbd_cdc_if.h"

static I2C_HandleTypeDef g_hi2c1;
static bq28z_hw_i2c_stm32g0_t g_hw_i2c;
static bq28z_sw_i2c_t g_sw_i2c;
static bq28z_ctx_t g_gauge;
static usb_cdc_service_t g_cdc_svc;

static void board_delay_ms(void *ctx, uint32_t ms) {
    (void)ctx;
    HAL_Delay(ms);
}

static uint32_t board_get_tick_ms(void *ctx) {
    (void)ctx;
    return HAL_GetTick();
}

static void board_pres_set(void *ctx, bool assert_low) {
    (void)ctx;
    /* Open-drain PRES wake line on PB0: low = assert, high-Z = release */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, assert_low ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static bool board_power_is_safe(void *ctx) {
    (void)ctx;
    /* Hardware power-good monitor pin PB1 (active-high from supervisor/ADC comparator) */
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_1) == GPIO_PIN_SET;
}

static void sw_scl_set(void *ctx, bool high) {
    (void)ctx;
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static bool sw_scl_read(void *ctx) {
    (void)ctx;
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_6) == GPIO_PIN_SET;
}
static void sw_sda_set(void *ctx, bool high) {
    (void)ctx;
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static bool sw_sda_read(void *ctx) {
    (void)ctx;
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_SET;
}
static void sw_delay_us(void *ctx, uint32_t us) {
    (void)ctx;
    volatile uint32_t cycles = us * 12u; /* ~48 MHz Cortex-M0+ busy-wait */
    while (cycles--) {
        __NOP();
    }
}

static size_t cdc_tx_write(void *io_ctx, const uint8_t *data, size_t len) {
    (void)io_ctx;
    uint32_t t0 = HAL_GetTick();
    while (CDC_Transmit_FS((uint8_t *)data, (uint16_t)len) == USBD_BUSY) {
        if ((HAL_GetTick() - t0) > 100u) {
            return 0u;
        }
    }
    return len;
}

void app_usb_cdc_rx_callback(const uint8_t *buf, uint32_t len) {
    (void)usb_cdc_service_rx_isr(&g_cdc_svc, buf, (size_t)len);
}

int main(void) {
    bq28z_hal_t hal = {0};

    HAL_Init();
    usb_cdc_clock_init_hsi48_crs();

#if BQ28Z_USE_SW_I2C
    bq28z_sw_i2c_gpio_t sw_gpio = {
        .scl_set = sw_scl_set,
        .scl_read = sw_scl_read,
        .sda_set = sw_sda_set,
        .sda_read = sw_sda_read,
        .delay_us = sw_delay_us,
        .ctx = NULL
    };
    (void)bq28z_sw_i2c_init(&g_sw_i2c, &sw_gpio, 5u, 500000u);
    hal.i2c_write = bq28z_sw_i2c_write;
    hal.i2c_read = bq28z_sw_i2c_read;
    hal.i2c_write_read = bq28z_sw_i2c_write_read;
    hal.i2c_bus_recover = bq28z_sw_i2c_recover;
    hal.user_ctx = &g_sw_i2c;
#else
    g_hi2c1.Instance = I2C1;
    g_hw_i2c.hi2c = &g_hi2c1;
    g_hw_i2c.scl_port = GPIOB;
    g_hw_i2c.scl_pin = GPIO_PIN_6;
    g_hw_i2c.sda_port = GPIOB;
    g_hw_i2c.sda_pin = GPIO_PIN_7;
    g_hw_i2c.timeout_ms = STM32G0_I2C_TIMEOUT_MS;
    (void)bq28z_hw_i2c_init(&g_hw_i2c);
    hal.i2c_write = bq28z_hw_i2c_write;
    hal.i2c_read = bq28z_hw_i2c_read;
    hal.i2c_write_read = bq28z_hw_i2c_write_read;
    hal.i2c_bus_recover = bq28z_hw_i2c_recover;
    hal.user_ctx = &g_hw_i2c;
#endif

    hal.delay_ms = board_delay_ms;
    hal.get_tick_ms = board_get_tick_ms;
    hal.pres_set = board_pres_set;
    hal.power_is_safe = board_power_is_safe;

    (void)bq28z_init(&g_gauge, &hal, bq28z_profile_bq28z610_v017());
    usb_cdc_service_init(&g_cdc_svc, &g_gauge, cdc_tx_write, NULL);

    for (;;) {
        usb_cdc_service_poll(&g_cdc_svc);
    }
}
#endif
