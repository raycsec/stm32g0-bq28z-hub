#include "bq28z/bq28z_api.h"
#include "mock_bq28z610.h"
#if BQ28Z_ENABLE_I2C_SW
#include "i2c_sw_bitbang.h"
#endif
#include <stdio.h>

/* Demonstrates minimal read-only SEALED telemetry using non-blocking bq28z_poll()
 * and compile-time/runtime selection between HW I2C and SW Bit-Bang I2C. */
static void on_done(bq28z_status_t st, void *user) {
    int *done_flag = (int *)user;
    *done_flag = (st == BQ28Z_OK) ? 1 : -1;
}

int main(void) {
    mock_bq28z610_t sim;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_std_info_t info;
    int done = 0;
    uint32_t now_ms = 0u;

    mock_bq28z610_init(&sim, 0x12345678u, 0x9ABCDEF0u);
    mock_bq28z610_bind_hal(&sim, &hal);

    /* To switch to STM32G0B1 SW bit-bang I2C on target hardware:
     *   bq28z_sw_i2c_init(&sw_bus, &gpio_ops, 5u, 500000u);
     *   hal.i2c_write = bq28z_sw_i2c_write; ...
     * To switch to STM32G0B1 HW I2C1:
     *   bq28z_hw_i2c_init(&hw_bus);
     *   hal.i2c_write = bq28z_hw_i2c_write; ... */
    if (bq28z_init(&ctx, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) {
        return 1;
    }

    bq28z_set_done_cb(&ctx, on_done, &done);
    if (bq28z_info_read_std_start(&ctx, &info) != BQ28Z_IN_PROGRESS) {
        return 2;
    }

    while (done == 0) {
        now_ms += 1u;
        sim.tick_ms = now_ms;
        (void)bq28z_poll(&ctx, now_ms);
    }
    if (done < 0) {
        return 3;
    }

    printf("SEALED telemetry: V=%u mV, I=%d mA, T=%u (0.1K), RSOC=%u%%, SOH=%u%%, Cycles=%u\n",
           info.voltage_mv, info.current_ma, info.temp_01k,
           info.rsoc_pct, info.soh_pct, info.cycle_count);
    return 0;
}
