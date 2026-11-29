#include "bq28z/bq28z.h"
#include "stm32g0_board_cfg.h"
#if BQ28Z_ENABLE_I2C_HW
#include "i2c_hw_stm32g0.h"
#endif
#if BQ28Z_ENABLE_I2C_SW
#include "i2c_sw_bitbang.h"
#endif
#if BQ28Z_ENABLE_USB_PROTO
#include "usb_cdc_service.h"
#include "usbd_cdc_if_hooks.h"
#endif

#if !BQ28Z_ENABLE_I2C_HW && !BQ28Z_ENABLE_I2C_SW
#error "STM32G0B1 firmware requires at least one of BQ28Z_ENABLE_I2C_HW=1 or BQ28Z_ENABLE_I2C_SW=1"
#endif

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"
#if BQ28Z_ENABLE_USB_PROTO
#include "usbd_cdc_if.h"
#endif

static bq28z_ctx_t g_gauge;
#if BQ28Z_ENABLE_USB_PROTO
static bq28z_proto_session_t g_cdc_session;
static uint8_t g_cdc_arena[BQ28Z_PROTO_MAX_PAYLOAD];
static usb_cdc_service_t g_cdc_svc;
#endif

/*
 * Override this weak hook in your firmware to service co-located latency-critical
 * bare-metal tasks (such as USB-PD 3.x UCPD GoodCRC / PS_RDY state machines).
 * It is called both in the main superloop AND during short I2C DMA waits.
 */
void app_pd_service_poll(void);
#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak)) void app_pd_service_poll(void) {}
#else
void app_pd_service_poll(void) {}
#endif

static void firmware_fatal_halt(void) {
    for (;;) {
        __WFI();
    }
}
#if (BQ28Z_USE_SW_I2C || !BQ28Z_ENABLE_I2C_HW) && BQ28Z_ENABLE_I2C_SW
static bq28z_sw_i2c_t g_sw_i2c;
static void sw_scl_set(void *c, bool h) {
    (void)c;
    HAL_GPIO_WritePin(STM32G0_I2C_SCL_PORT, STM32G0_I2C_SCL_PIN, h ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static bool sw_scl_read(void *c) {
    (void)c;
    return HAL_GPIO_ReadPin(STM32G0_I2C_SCL_PORT, STM32G0_I2C_SCL_PIN) == GPIO_PIN_SET;
}
static void sw_sda_set(void *c, bool h) {
    (void)c;
    HAL_GPIO_WritePin(STM32G0_I2C_SDA_PORT, STM32G0_I2C_SDA_PIN, h ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static bool sw_sda_read(void *c) {
    (void)c;
    return HAL_GPIO_ReadPin(STM32G0_I2C_SDA_PORT, STM32G0_I2C_SDA_PIN) == GPIO_PIN_SET;
}
static void sw_delay_us(void *c, uint32_t us) {
    uint32_t ticks;
    (void)c;
    if (us > 1000000u) { us = 1000000u; }
    ticks = us * 12u;
    for (volatile uint32_t i = 0u; i < ticks; ++i) { __NOP(); }
}
#elif BQ28Z_ENABLE_I2C_HW
static I2C_HandleTypeDef g_hi2c;
static bq28z_hw_i2c_stm32g0_t g_hw_i2c;
static void hw_i2c_coop_yield(void *ctx) {
    (void)ctx;
    app_pd_service_poll();
}
void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *hi2c) { if (hi2c == &g_hi2c) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); } }
void HAL_I2C_MasterRxCpltCallback(I2C_HandleTypeDef *hi2c) { if (hi2c == &g_hi2c) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); } }
void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c) { if (hi2c == &g_hi2c) { bq28z_hw_i2c_on_dma_complete(&g_hw_i2c); } }
void HAL_I2C_AbortCpltCallback(I2C_HandleTypeDef *hi2c) { if (hi2c == &g_hi2c) { bq28z_hw_i2c_on_dma_error(&g_hw_i2c, BQ28Z_ERR_I2C_TIMEOUT); } }
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c) {
    if (hi2c == &g_hi2c) {
        uint32_t err = HAL_I2C_GetError(hi2c);
        bq28z_status_t st = (err & HAL_I2C_ERROR_AF) ? BQ28Z_ERR_I2C_NACK :
                            (err & (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_ARLO)) ? BQ28Z_ERR_I2C_BUS :
                            BQ28Z_ERR_I2C_TIMEOUT;
        bq28z_hw_i2c_on_dma_error(&g_hw_i2c, st);
    }
}
#endif

static void board_system_clock_48mhz(void) {
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    /* Configure 48 MHz SYSCLK/PCLK1 from HSI16 PLL (I2C2 uses HSI16 16 MHz kernel clock) */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_ON;
    osc.HSIDiv = RCC_HSI_DIV1;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    osc.PLL.PLLM = RCC_PLLM_DIV1;
    osc.PLL.PLLN = 12u;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = RCC_PLLQ_DIV2;
    osc.PLL.PLLR = RCC_PLLR_DIV4;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) { firmware_fatal_halt(); }

    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_1) != HAL_OK) { firmware_fatal_halt(); }
}

static void board_gpio_init(void) {
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    /* Pre-latch ODR=1 before switching to OUTPUT_OD to prevent startup low glitches */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, GPIO_PIN_SET);
    /* PB0: PRES open-drain control; PB1: PWR_GOOD input */
    gpio.Pin = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_1;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &gpio);

#if (BQ28Z_USE_SW_I2C || !BQ28Z_ENABLE_I2C_HW) && BQ28Z_ENABLE_I2C_SW
    STM32G0_I2C_GPIO_CLK_ENABLE();
    HAL_GPIO_WritePin(STM32G0_I2C_SCL_PORT, STM32G0_I2C_SCL_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(STM32G0_I2C_SDA_PORT, STM32G0_I2C_SDA_PIN, GPIO_PIN_SET);
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = STM32G0_I2C_SCL_PIN;
    HAL_GPIO_Init(STM32G0_I2C_SCL_PORT, &gpio);
    gpio.Pin = STM32G0_I2C_SDA_PIN;
    HAL_GPIO_Init(STM32G0_I2C_SDA_PORT, &gpio);
#endif
}

static uint32_t board_get_tick_ms(void *ctx) { (void)ctx; return HAL_GetTick(); }
static void board_yield(void *ctx) {
    (void)ctx;
    app_pd_service_poll();
}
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

#if BQ28Z_ENABLE_USB_PROTO
extern void MX_USB_Device_Init(void);
static size_t cdc_tx_nonblocking(void *io_ctx, const uint8_t *data, size_t len) {
    (void)io_ctx;
    if (!data || len == 0u) { return 0u; }
    return (CDC_Transmit_FS((uint8_t *)(uintptr_t)data, (uint16_t)len) == USBD_OK) ? len : 0u;
}
void app_usb_cdc_rx_callback(const uint8_t *buf, uint32_t len) {
    (void)usb_cdc_service_rx_isr(&g_cdc_svc, buf, (size_t)len);
}
void app_usb_cdc_tx_cplt_callback(void) {
    usb_cdc_service_tx_cplt_isr(&g_cdc_svc);
}
void app_usb_cdc_reset_callback(void) {
    usb_cdc_service_reset_tx(&g_cdc_svc);
}
#endif

int main(void) {
    bq28z_hal_t hal = {0};

    HAL_Init();
    board_system_clock_48mhz();
    board_gpio_init();
#if BQ28Z_ENABLE_USB_PROTO
    if (usb_cdc_clock_init_hsi48_crs() != BQ28Z_OK) {
        firmware_fatal_halt();
    }
#endif
#if BQ28Z_USE_HW_CRC
    __HAL_RCC_CRC_CLK_ENABLE();
#endif

#if (BQ28Z_USE_SW_I2C || !BQ28Z_ENABLE_I2C_HW) && BQ28Z_ENABLE_I2C_SW
    bq28z_sw_i2c_gpio_t gpio = { sw_scl_set, sw_scl_read, sw_sda_set, sw_sda_read, sw_delay_us, NULL };
    if (bq28z_sw_i2c_init(&g_sw_i2c, &gpio, 5u, 500000u) != BQ28Z_OK) {
        firmware_fatal_halt();
    }
    hal.i2c_write = bq28z_sw_i2c_write;
    hal.i2c_read = bq28z_sw_i2c_read;
    hal.i2c_write_read = bq28z_sw_i2c_write_read;
    hal.i2c_bus_recover = bq28z_sw_i2c_recover;
    hal.user_ctx = &g_sw_i2c;
#elif BQ28Z_ENABLE_I2C_HW
    g_hi2c.Instance = STM32G0_I2C_INSTANCE;
    g_hw_i2c.hi2c = &g_hi2c;
    g_hw_i2c.scl_port = STM32G0_I2C_SCL_PORT;
    g_hw_i2c.scl_pin = STM32G0_I2C_SCL_PIN;
    g_hw_i2c.sda_port = STM32G0_I2C_SDA_PORT;
    g_hw_i2c.sda_pin = STM32G0_I2C_SDA_PIN;
    g_hw_i2c.timeout_ms = STM32G0_I2C_TIMEOUT_MS;
    if (bq28z_hw_i2c_init(&g_hw_i2c) != BQ28Z_OK) {
        firmware_fatal_halt();
    }
    bq28z_hw_i2c_set_yield(&g_hw_i2c, hw_i2c_coop_yield, NULL);
    hal.i2c_write = bq28z_hw_i2c_write;
    hal.i2c_read = bq28z_hw_i2c_read;
    hal.i2c_write_read = bq28z_hw_i2c_write_read;
    hal.i2c_poll = bq28z_hw_i2c_poll;
    hal.i2c_bus_recover = bq28z_hw_i2c_recover;
    hal.user_ctx = &g_hw_i2c;
#endif

    hal.get_tick_ms = board_get_tick_ms;
    hal.yield = board_yield;
    hal.pres_set = board_pres_set;
    hal.pres_is_asserted = board_pres_is_asserted;
    hal.power_is_safe = board_power_is_safe;

    if (bq28z_init(&g_gauge, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) {
        firmware_fatal_halt();
    }
#if BQ28Z_ENABLE_USB_PROTO
    bq28z_proto_session_init(&g_cdc_session, g_cdc_arena, sizeof(g_cdc_arena));
    usb_cdc_service_init(&g_cdc_svc, &g_gauge, cdc_tx_nonblocking, NULL);
    usb_cdc_service_enable_tx_cplt_gate(&g_cdc_svc, true);
    usb_cdc_service_bind_session(&g_cdc_svc, &g_cdc_session);
    /* Start USB device stack only after g_cdc_svc is fully initialized */
    MX_USB_Device_Init();
#endif

    for (;;) {
        app_pd_service_poll();
        (void)bq28z_poll(&g_gauge, HAL_GetTick());
#if BQ28Z_ENABLE_USB_PROTO
        usb_cdc_service_poll(&g_cdc_svc);
#endif
    }
}
#else
typedef int bq28z_stm32_firmware_example_tu_t;
#endif
