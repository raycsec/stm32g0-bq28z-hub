#include "bq28z.h"
#include "bq28z_proto.h"
#include "i2c_sw_bitbang.h"
#include "usb_cdc_service.h"
#include "mock_bq28z610.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Synthetic test keys only (never real production keys) */
#define TEST_UNSEAL_KEY   0x12345678u
#define TEST_FA_KEY       0x9ABCDEF0u
#define TEST_NEW_UNSEAL   0x11223344u
#define TEST_NEW_FA       0x55667788u

static int g_passed = 0;

#define RUN_TEST(fn) do { \
    fn(); \
    g_passed++; \
    printf("[PASS] %s\n", #fn); \
} while (0)

static void test_sealed_full_telemetry(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_std_info_t info;
    bq28z_ext_status_t ext;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    assert(bq28z_info_read_std(&ctx, &info) == BQ28Z_OK);
    assert(info.voltage_mv == 7840u);
    assert(info.current_ma == -520);
    assert(info.temp_01k == 2985u);
    assert(info.rsoc_pct == 78u);
    assert(info.soh_pct == 98u);
    assert(info.cycle_count == 12u);
    assert(info.design_cap_mah == 4400u);

    assert(bq28z_info_read_ext_status(&ctx, &ext) == BQ28Z_OK);
    assert(ext.id.device_type == 0x2610u);
    assert(ext.id.fw_version == 0x0017u);
    assert(ext.id.fw_build == 22u);
    assert(ext.sec_state == BQ28Z_SEC_SEALED);
    assert(ext.da1.cell1_mv == 3920u && ext.da1.cell2_mv == 3920u);
    assert(ext.da2.int_temp_01k == 2985u);
    assert(ext.it.qmax_cell1_mah == 4400u);
    assert(strcmp(ext.strings.device_name, "bq28z610") == 0);
    assert(strcmp(ext.strings.manufacturer_name, "Texas Instruments") == 0);
}

static void test_security_engine_timing_and_cooldown(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    /* Wrong key triggers security failure + cooldown guard */
    assert(bq28z_sec_unseal(&ctx, 0xDEADBEEFu) == BQ28Z_ERR_SECURITY);
    assert(bq28z_sec_unseal(&ctx, TEST_UNSEAL_KEY) == BQ28Z_ERR_COOLDOWN);

    /* Advance past cooldown */
    dev.tick_ms += 5000u;

    /* Inter-word timing > 4000 ms rejected */
    dev.inject_inter_word_delay_ms = 4100u;
    assert(bq28z_sec_unseal(&ctx, TEST_UNSEAL_KEY) == BQ28Z_ERR_TIMING);
    dev.inject_inter_word_delay_ms = 0u;
    dev.key_word1_pending = false;
    dev.tick_ms += 5000u;

    /* Valid two-stage unlock */
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_info_read_op_status(&ctx, NULL, &sec) == BQ28Z_OK);
    assert(sec == BQ28Z_SEC_FULL_ACCESS);

    /* Control subcommands */
    assert(bq28z_sec_pf_clear(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_fet_control(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_gauge_en(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_reset(&ctx) == BQ28Z_OK);
    assert(dev.pf_clear_count == 1u && dev.fet_ctrl_count == 1u &&
           dev.gauge_en_count == 1u && dev.reset_count == 1u);

    /* Seal via 0x0040, then test 0x0030 fallback */
    assert(bq28z_sec_seal(&ctx) == BQ28Z_OK);
    assert(bq28z_info_read_op_status(&ctx, NULL, &sec) == BQ28Z_OK);
    assert(sec == BQ28Z_SEC_SEALED);

    dev.use_legacy_seal_only = true;
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_sec_seal(&ctx) == BQ28Z_OK);
}

static void test_data_flash_and_key_update(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    int32_t val = 0;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    /* SEALED write must fail */
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 42) == BQ28Z_ERR_SECURITY);

    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 77) == BQ28Z_OK);
    assert(bq28z_df_get_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, &val) == BQ28Z_OK);
    assert(val == 77);

    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_QMAX_CELL1, 4800) == BQ28Z_OK);
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH, 5000) == BQ28Z_OK);
    assert(bq28z_df_get_param(&ctx, BQ28Z_DF_PARAM_QMAX_CELL1, &val) == BQ28Z_OK);
    assert(val == 4800);
    assert(bq28z_df_get_param(&ctx, BQ28Z_DF_PARAM_DESIGN_CAPACITY_MAH, &val) == BQ28Z_OK);
    assert(val == 5000);

    /* Security keys update requires double confirmation magic */
    assert(bq28z_df_update_security_keys(&ctx, TEST_NEW_UNSEAL, TEST_NEW_FA,
                                         BQ28Z_KEY_CONFIRM_MAGIC, 0u) == BQ28Z_ERR_SECURITY);
    assert(bq28z_df_update_security_keys(&ctx, TEST_NEW_UNSEAL, TEST_NEW_FA,
                                         BQ28Z_KEY_CONFIRM_MAGIC,
                                         BQ28Z_KEY_CONFIRM_MAGIC) == BQ28Z_OK);
    assert(bq28z_sec_seal(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_unlock_full(&ctx, TEST_NEW_UNSEAL, TEST_NEW_FA) == BQ28Z_OK);
}

typedef struct {
    uint8_t buf[64];
    size_t  len;
} dump_cap_t;

static bq28z_status_t dump_cap_cb(bq28z_rom_region_t r, uint32_t a,
                                  const uint8_t *d, size_t n, void *u) {
    dump_cap_t *c = (dump_cap_t *)u;
    (void)r; (void)a;
    memcpy(&c->buf[c->len], d, n);
    c->len += n;
    return BQ28Z_OK;
}

static void test_rom_flash_power_interlock_and_recover(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    uint8_t df_blk[64];
    uint8_t if_blk[64];
    uint8_t ifib_blk[32];
    dump_cap_t cap;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);

    for (size_t i = 0u; i < 64u; ++i) {
        df_blk[i] = (uint8_t)(0x10u + i);
        if_blk[i] = (uint8_t)(0xA0u ^ i);
    }
    memset(ifib_blk, 0xFF, sizeof(ifib_blk));
    ifib_blk[0] = 0xAFu;
    ifib_blk[1] = 0x5Au;
    ifib_blk[2] = 0x91u;
    ifib_blk[3] = 0xD3u;

    /* Power-rail sag during flash must abort and refuse unsafe exit */
    dev.power_safe = false;
    assert(bq28z_rom_flash_begin(&ctx, true, true) == BQ28Z_ERR_POWER_UNSAFE);
    dev.power_safe = true;

    assert(bq28z_rom_flash_begin(&ctx, true, true) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_DF, 0x004000u, df_blk, sizeof(df_blk)) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IF, 0x100000u, if_blk, sizeof(if_blk)) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IFIB, 0x140000u, ifib_blk, sizeof(ifib_blk)) == BQ28Z_OK);
    /* Before flash_end, IFIB[0..1] must still be 0xFF 0xFF (fail-safe invariant) */
    assert(dev.ifib[0] == 0xFFu && dev.ifib[1] == 0xFFu);

    /* Dump and verify DF + IF while in ROM */
    memset(&cap, 0, sizeof(cap));
    assert(bq28z_rom_dump(&ctx, BQ28Z_ROM_REGION_DF, 0u, 64u, dump_cap_cb, &cap) == BQ28Z_OK);
    assert(cap.len == 64u && memcmp(cap.buf, df_blk, 64u) == 0);

    assert(bq28z_rom_flash_end(&ctx, true) == BQ28Z_OK);
    assert(!dev.in_rom);
    assert(dev.ifib[0] == 0xAFu && dev.ifib[1] == 0x5Au);

    /* Bus fault auto-recovery test */
    dev.inject_bus_fault_once = true;
    uint16_t v = 0u;
    assert(bq28z_read_std_u16(&ctx, 0x08u, &v) == BQ28Z_OK);
    assert(v == 7840u && dev.bus_recover_count == 1u);

    /* Stuck-in-ROM recovery test */
    dev.in_rom = true;
    assert(bq28z_rom_recover(&ctx, true) == BQ28Z_OK);
    assert(!dev.in_rom);
}

/* Mock open-drain GPIO slave for i2c_sw_bitbang (tests clock stretching + 9-clock recovery) */
typedef struct {
    bool master_scl;
    bool master_sda;
    bool slave_hold_sda_low;
    int  stretch_remaining;
    int  scl_pulses;
    bool prev_scl;
} mock_gpio_bus_t;

static void mg_scl_set(void *c, bool h) {
    mock_gpio_bus_t *b = (mock_gpio_bus_t *)c;
    if (!b->prev_scl && h) {
        b->scl_pulses++;
        if (b->slave_hold_sda_low && b->scl_pulses >= 5) {
            b->slave_hold_sda_low = false;
        }
    }
    b->prev_scl = h;
    b->master_scl = h;
}
static bool mg_scl_read(void *c) {
    mock_gpio_bus_t *b = (mock_gpio_bus_t *)c;
    if (!b->master_scl) {
        return false;
    }
    if (b->stretch_remaining > 0) {
        b->stretch_remaining--;
        return false;
    }
    return true;
}
static void mg_sda_set(void *c, bool h) { ((mock_gpio_bus_t *)c)->master_sda = h; }
static bool mg_sda_read(void *c) {
    mock_gpio_bus_t *b = (mock_gpio_bus_t *)c;
    return b->master_sda && !b->slave_hold_sda_low;
}
static void mg_delay_us(void *c, uint32_t us) { (void)c; (void)us; }

static void test_sw_i2c_clock_stretch_and_recovery(void) {
    mock_gpio_bus_t g = { true, true, true, 0, 0, true };
    bq28z_sw_i2c_gpio_t gpio = { mg_scl_set, mg_scl_read, mg_sda_set, mg_sda_read, mg_delay_us, &g };
    bq28z_sw_i2c_t bus;
    uint8_t dummy = 0x08u;

    assert(bq28z_sw_i2c_init(&bus, &gpio, 5u, 10u) == BQ28Z_OK);
    /* SDA stuck low -> start detects bus fault -> 9-clock recovery frees SDA */
    assert(bq28z_sw_i2c_write(&bus, 0x55u, &dummy, 1u) == BQ28Z_ERR_I2C_BUS);
    assert(bq28z_sw_i2c_recover(&bus) == BQ28Z_OK);
    assert(!g.slave_hold_sda_low);

    /* Clock stretching within timeout succeeds (NACK because no active slave ACK) */
    g.stretch_remaining = 4;
    assert(bq28z_sw_i2c_write(&bus, 0x55u, &dummy, 1u) == BQ28Z_ERR_I2C_NACK);

    /* Clock stretching exceeding timeout fails deterministically */
    g.stretch_remaining = 100;
    assert(bq28z_sw_i2c_write(&bus, 0x55u, &dummy, 1u) == BQ28Z_ERR_I2C_TIMEOUT);
}

typedef struct {
    uint8_t tx[BQ28Z_PROTO_MAX_FRAME];
    size_t  len;
} cdc_cap_t;

static size_t cdc_cap_tx(void *io, const uint8_t *d, size_t n) {
    cdc_cap_t *c = (cdc_cap_t *)io;
    memcpy(c->tx, d, n);
    c->len = n;
    return n;
}

static void test_proto_and_usb_cdc_service(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    usb_cdc_service_t svc;
    cdc_cap_t cap = { {0}, 0u };
    uint8_t req_buf[32];
    bq28z_proto_parser_t resp_parser;
    bq28z_proto_frame_t resp_frame;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);
    usb_cdc_service_init(&svc, &ctx, cdc_cap_tx, &cap);

    size_t n = bq28z_proto_encode(BQ28Z_CMD_PING, 9u, NULL, 0u, req_buf, sizeof(req_buf));
    assert(n == 9u);

    /* Feed leading noise + valid frame via ISR ring buffer */
    uint8_t noise[3] = { 0x12u, 0xAAu, 0x00u };
    assert(usb_cdc_service_rx_isr(&svc, noise, sizeof(noise)) == sizeof(noise));
    assert(usb_cdc_service_rx_isr(&svc, req_buf, n) == n);
    usb_cdc_service_poll(&svc);
    assert(cap.len > 0u);

    bq28z_proto_parser_init(&resp_parser);
    bool got = false;
    for (size_t i = 0u; i < cap.len; ++i) {
        if (bq28z_proto_parser_feed(&resp_parser, cap.tx[i], &resp_frame)) {
            got = true;
        }
    }
    assert(got);
    assert(resp_frame.cmd == (BQ28Z_CMD_PING | BQ28Z_PROTO_RESP_MASK));
    assert(resp_frame.seq == 9u);
    assert(resp_frame.len == 7u);
    assert(resp_frame.payload[0] == 0u && resp_frame.payload[1] == 0u);
    assert(resp_frame.payload[3] == 0x10u && resp_frame.payload[4] == 0x26u);
}

int main(void) {
    RUN_TEST(test_sealed_full_telemetry);
    RUN_TEST(test_security_engine_timing_and_cooldown);
    RUN_TEST(test_data_flash_and_key_update);
    RUN_TEST(test_rom_flash_power_interlock_and_recover);
    RUN_TEST(test_sw_i2c_clock_stretch_and_recovery);
    RUN_TEST(test_proto_and_usb_cdc_service);
    printf("All %d C99 test suites passed.\n", g_passed);
    return 0;
}
