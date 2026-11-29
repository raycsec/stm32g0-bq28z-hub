#include "bq28z/bq28z_i2c_mux.h"
#include "bq28z/bq28z_pd_bridge.h"
#include "bq28z/bq28z.h"
#include "bq28z/bq28z_proto.h"
#include "i2c_sw_bitbang.h"
#include "usb_cdc_service.h"
#include "mock_bq28z610.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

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
    assert(info.current_ma == -120);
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
    assert(strcmp(ext.strings.device_name, "bq28z610") == 0);
}

static void test_security_engine_timing_and_cooldown(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    assert(bq28z_sec_unseal(&ctx, 0xDEADBEEFu) == BQ28Z_ERR_SECURITY);
    assert(bq28z_sec_unseal(&ctx, TEST_UNSEAL_KEY) == BQ28Z_ERR_COOLDOWN);
    dev.tick_ms += 5000u;

    dev.inject_inter_word_delay_ms = 4100u;
    assert(bq28z_sec_unseal(&ctx, TEST_UNSEAL_KEY) == BQ28Z_ERR_TIMING);
    dev.inject_inter_word_delay_ms = 0u;
    dev.key_word1_pending = false;
    dev.tick_ms += 5000u;

    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_info_read_op_status(&ctx, NULL, &sec) == BQ28Z_OK);
    assert(sec == BQ28Z_SEC_FULL_ACCESS);

    assert(bq28z_sec_pf_clear(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_fet_control(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_gauge_en(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_reset(&ctx) == BQ28Z_OK);
    assert(bq28z_sec_seal(&ctx) == BQ28Z_OK);

    dev.use_legacy_seal_only = true;
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_sec_seal(&ctx) == BQ28Z_OK);
}

static void test_full_7point_interlocks(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_interlock_report_t rep;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);

    /* Healthy baseline passes all interlocks */
    assert(bq28z_interlock_check(&ctx, BQ28Z_OP_CLASS_ROM_WRITE, true, &rep) == BQ28Z_ILOCK_NONE);

    /* Over-temperature (> 45 C) rejected */
    dev.sim_temp_01k = 3300u;
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 10) == BQ28Z_ERR_INTERLOCK);
    assert((ctx.last_interlock_mask & BQ28Z_ILOCK_TEMP_OUT_OF_RANGE) != 0u);
    dev.sim_temp_01k = 2985u;

    /* High load current (> 500 mA) rejected */
    dev.sim_current_ma = -1500;
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 10) == BQ28Z_ERR_INTERLOCK);
    assert((ctx.last_interlock_mask & BQ28Z_ILOCK_CURRENT_TOO_HIGH) != 0u);
    dev.sim_current_ma = -120;

    /* PRES asserted rejected */
    dev.pres_asserted_low = true;
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 10) == BQ28Z_ERR_INTERLOCK);
    assert((ctx.last_interlock_mask & BQ28Z_ILOCK_PRES_ASSERTED) != 0u);
    dev.pres_asserted_low = false;

    /* Bus unhealthy rejected */
    dev.bus_healthy = false;
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 10) == BQ28Z_ERR_INTERLOCK);
    assert((ctx.last_interlock_mask & BQ28Z_ILOCK_BUS_FAULT) != 0u);
    dev.bus_healthy = true;
}

static void test_nonblocking_async_state_machine(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    uint8_t mac_out[16];
    size_t mac_len = 0u;
    uint8_t df_val[2] = { 0x37u, 0x00u };
    int ticks = 0;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    /* Non-blocking MAC read returns IN_PROGRESS immediately and finishes after 2 ticks */
    assert(bq28z_mac_read_start(&ctx, 0x0001u, mac_out, sizeof(mac_out), &mac_len) == BQ28Z_IN_PROGRESS);
    assert(bq28z_task_is_busy(&ctx));
    assert(bq28z_task_step(&ctx) == BQ28Z_IN_PROGRESS);
    dev.tick_ms += 2u;
    assert(bq28z_task_step(&ctx) == BQ28Z_OK);
    assert(!bq28z_task_is_busy(&ctx));
    assert(mac_len == 2u && mac_out[0] == 0x10u && mac_out[1] == 0x26u);

    /* Non-blocking DF write advances without blocking */
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_df_write_start(&ctx, 0x4240u, df_val, 2u) == BQ28Z_IN_PROGRESS);
    bq28z_status_t st = BQ28Z_IN_PROGRESS;
    while (st == BQ28Z_IN_PROGRESS) {
        dev.tick_ms += 10u;
        ticks++;
        st = bq28z_task_step(&ctx);
    }
    assert(st == BQ28Z_OK && ticks >= 10);

    /* Non-blocking ROM flash begin */
    assert(bq28z_rom_flash_begin_start(&ctx, true, true) == BQ28Z_IN_PROGRESS);
    st = BQ28Z_IN_PROGRESS;
    ticks = 0;
    while (st == BQ28Z_IN_PROGRESS) {
        dev.tick_ms += 50u;
        ticks++;
        st = bq28z_task_step(&ctx);
    }
    assert(st == BQ28Z_OK && ticks > 10);
}

static void test_data_flash_and_key_update(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    int32_t val = 0;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 42) == BQ28Z_ERR_SECURITY);
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_df_set_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, 77) == BQ28Z_OK);
    assert(bq28z_df_get_param(&ctx, BQ28Z_DF_PARAM_CYCLE_COUNT, &val) == BQ28Z_OK && val == 77);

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
    uint8_t df_blk[64], if_blk[64], ifib_blk[32];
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
    ifib_blk[0] = 0xAFu; ifib_blk[1] = 0x5Au;

    dev.power_safe = false;
    assert(bq28z_rom_flash_begin(&ctx, true, true) == BQ28Z_ERR_POWER_UNSAFE);
    dev.power_safe = true;

    assert(bq28z_rom_flash_begin(&ctx, true, true) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_DF, 0x004000u, df_blk, sizeof(df_blk)) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IF, 0x100000u, if_blk, sizeof(if_blk)) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IFIB, 0x140000u, ifib_blk, sizeof(ifib_blk)) == BQ28Z_OK);
    assert(dev.ifib[0] == 0xFFu && dev.ifib[1] == 0xFFu);

    memset(&cap, 0, sizeof(cap));
    assert(bq28z_rom_dump(&ctx, BQ28Z_ROM_REGION_DF, 0u, 64u, dump_cap_cb, &cap) == BQ28Z_OK);
    assert(cap.len == 64u && memcmp(cap.buf, df_blk, 64u) == 0);

    assert(bq28z_rom_flash_end(&ctx, true) == BQ28Z_OK);
    assert(!dev.in_rom && dev.ifib[0] == 0xAFu && dev.ifib[1] == 0x5Au);

    dev.inject_bus_fault_once = true;
    uint16_t v = 0u;
    assert(bq28z_read_std_u16(&ctx, 0x08u, &v) == BQ28Z_OK && v == 7840u && dev.bus_recover_count == 1u);

    dev.in_rom = true;
    assert(bq28z_rom_recover(&ctx, true) == BQ28Z_OK && !dev.in_rom);
}

typedef struct {
    bool master_scl, master_sda, slave_hold_sda_low;
    int  stretch_remaining, scl_pulses;
    bool prev_scl;
} mock_gpio_bus_t;

static void mg_scl_set(void *c, bool h) {
    mock_gpio_bus_t *b = (mock_gpio_bus_t *)c;
    if (!b->prev_scl && h) {
        b->scl_pulses++;
        if (b->slave_hold_sda_low && b->scl_pulses >= 5) { b->slave_hold_sda_low = false; }
    }
    b->prev_scl = h; b->master_scl = h;
}
static bool mg_scl_read(void *c) {
    mock_gpio_bus_t *b = (mock_gpio_bus_t *)c;
    if (!b->master_scl) { return false; }
    if (b->stretch_remaining > 0) { b->stretch_remaining--; return false; }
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
    assert(bq28z_sw_i2c_write(&bus, 0x55u, &dummy, 1u) == BQ28Z_ERR_I2C_BUS);
    assert(bq28z_sw_i2c_recover(&bus) == BQ28Z_OK && !g.slave_hold_sda_low);
    g.stretch_remaining = 4;
    assert(bq28z_sw_i2c_write(&bus, 0x55u, &dummy, 1u) == BQ28Z_ERR_I2C_NACK);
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

static void test_handshake_arena_and_usb_cdc(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    uint8_t shared_arena[320];
    bq28z_proto_session_t sess;
    usb_cdc_service_t svc;
    cdc_cap_t cap = { {0}, 0u };
    uint8_t req_buf[32];
    bq28z_proto_parser_t rp;
    bq28z_proto_frame_t rf;

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);
    bq28z_proto_session_init(&sess, shared_arena, sizeof(shared_arena));
    usb_cdc_service_init(&svc, &ctx, cdc_cap_tx, &cap);
    usb_cdc_service_bind_session(&svc, &sess);

    /* Before HANDSHAKE: zero arena claimed, GET_INFO rejected with ERR_NO_SESSION (-17) */
    assert(sess.arena_claimed == 0u && !sess.active);
    size_t n = bq28z_proto_encode(BQ28Z_CMD_GET_INFO, 1u, NULL, 0u, req_buf, sizeof(req_buf));
    usb_cdc_service_rx_isr(&svc, req_buf, n);
    usb_cdc_service_poll(&svc);
    bq28z_proto_parser_init(&rp);
    bool parsed_no_sess = false;
    for (size_t i = 0u; i < cap.len; ++i) {
        if (bq28z_proto_parser_feed(&rp, cap.tx[i], &rf)) {
            parsed_no_sess = true;
            break;
        }
    }
    assert(parsed_no_sess && rf.len >= 2u);
    assert((int16_t)((uint16_t)rf.payload[0] | ((uint16_t)rf.payload[1] << 8u)) == BQ28Z_ERR_NO_SESSION);

    /* HANDSHAKE for INFO-only claims only 64 B of shared arena (not 320 B!) */
    uint8_t hs_pay[6] = { 0x01u, 0x00u, 0x00u, 0x00u, 0x40u, 0x01u };
    n = bq28z_proto_encode(BQ28Z_CMD_HANDSHAKE, 2u, hs_pay, sizeof(hs_pay), req_buf, sizeof(req_buf));
    cap.len = 0u;
    usb_cdc_service_rx_isr(&svc, req_buf, n);
    usb_cdc_service_poll(&svc);
    assert(sess.active && sess.arena_claimed == 64u);

    /* DISCONNECT releases & zeroes arena back to 0 B */
    n = bq28z_proto_encode(BQ28Z_CMD_DISCONNECT, 3u, NULL, 0u, req_buf, sizeof(req_buf));
    cap.len = 0u;
    usb_cdc_service_rx_isr(&svc, req_buf, n);
    usb_cdc_service_poll(&svc);
    assert(!sess.active && sess.arena_claimed == 0u);
}


static void test_dual_slot_concurrency(void) {
    mock_bq28z610_t sim_a, sim_b;
    bq28z_hal_t hal_a, hal_b;
    bq28z_ctx_t slot_a, slot_b;
    bq28z_std_info_t info_a, info_b;
    uint8_t cc_a[2] = { 0x4Du, 0x00u }; /* 77 */
    uint8_t cc_b[2] = { 0x63u, 0x00u }; /* 99 */
    uint8_t rb_a[2] = {0}, rb_b[2] = {0};

    mock_bq28z610_init(&sim_a, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_init(&sim_b, TEST_NEW_UNSEAL, TEST_NEW_FA);
    mock_bq28z610_bind_hal(&sim_a, &hal_a);
    mock_bq28z610_bind_hal(&sim_b, &hal_b);

    assert(bq28z_init(&slot_a, &hal_a, NULL) == BQ28Z_OK);
    assert(bq28z_init(&slot_b, &hal_b, NULL) == BQ28Z_OK);

    /* Interleaved non-blocking telemetry + two-stage unlock on both slots simultaneously */
    assert(bq28z_info_read_std_start(&slot_a, &info_a) == BQ28Z_IN_PROGRESS);
    assert(bq28z_info_read_std_start(&slot_b, &info_b) == BQ28Z_IN_PROGRESS);
    bq28z_status_t sa = BQ28Z_IN_PROGRESS, sb = BQ28Z_IN_PROGRESS;
    while (sa == BQ28Z_IN_PROGRESS || sb == BQ28Z_IN_PROGRESS) {
        sim_a.tick_ms += 1u;
        sim_b.tick_ms += 1u;
        if (sa == BQ28Z_IN_PROGRESS) { sa = bq28z_poll(&slot_a, sim_a.tick_ms); }
        if (sb == BQ28Z_IN_PROGRESS) { sb = bq28z_poll(&slot_b, sim_b.tick_ms); }
    }
    assert(sa == BQ28Z_OK && sb == BQ28Z_OK);
    assert(info_a.voltage_mv == 7840u && info_b.voltage_mv == 7840u);

    assert(bq28z_sec_unlock_start(&slot_a, TEST_UNSEAL_KEY, TEST_FA_KEY, 3u) == BQ28Z_IN_PROGRESS);
    assert(bq28z_sec_unlock_start(&slot_b, TEST_NEW_UNSEAL, TEST_NEW_FA, 3u) == BQ28Z_IN_PROGRESS);
    sa = BQ28Z_IN_PROGRESS; sb = BQ28Z_IN_PROGRESS;
    while (sa == BQ28Z_IN_PROGRESS || sb == BQ28Z_IN_PROGRESS) {
        sim_a.tick_ms += 2u;
        sim_b.tick_ms += 2u;
        if (sa == BQ28Z_IN_PROGRESS) { sa = bq28z_poll(&slot_a, sim_a.tick_ms); }
        if (sb == BQ28Z_IN_PROGRESS) { sb = bq28z_poll(&slot_b, sim_b.tick_ms); }
    }
    assert(sa == BQ28Z_OK && sb == BQ28Z_OK);

    assert(bq28z_df_write_start(&slot_a, 0x4240u, cc_a, 2u) == BQ28Z_IN_PROGRESS);
    assert(bq28z_df_write_start(&slot_b, 0x4240u, cc_b, 2u) == BQ28Z_IN_PROGRESS);
    sa = BQ28Z_IN_PROGRESS; sb = BQ28Z_IN_PROGRESS;
    while (sa == BQ28Z_IN_PROGRESS || sb == BQ28Z_IN_PROGRESS) {
        sim_a.tick_ms += 10u;
        sim_b.tick_ms += 10u;
        if (sa == BQ28Z_IN_PROGRESS) { sa = bq28z_poll(&slot_a, sim_a.tick_ms); }
        if (sb == BQ28Z_IN_PROGRESS) { sb = bq28z_poll(&slot_b, sim_b.tick_ms); }
    }
    assert(sa == BQ28Z_OK && sb == BQ28Z_OK);
    assert(bq28z_df_read(&slot_a, 0x4240u, rb_a, 2u) == BQ28Z_OK && rb_a[0] == 77u);
    assert(bq28z_df_read(&slot_b, 0x4240u, rb_b, 2u) == BQ28Z_OK && rb_b[0] == 99u);
}

static void test_tiered_polling_hotplug_and_pd_bridge(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_fast_info_t fast;
    bq28z_slow_info_t slow;
    bq28z_hotplug_t hp;
    bq28z_std_info_t info;
    bq28z_ext_status_t ext;
    bq28z_pd_bcdb_t bcdb;
    bq28z_pd_bsdo_t bsdo;
    bq28z_pd_midb_t midb;
    uint8_t bcdb_wire[9];

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    /* Hot-plug state machine: ABSENT -> DEBOUNCE -> PROBE -> ONLINE -> FAULT -> ONLINE -> ABSENT */
    bq28z_hotplug_init(&hp, 50u);
    assert(bq28z_hotplug_step(&ctx, &hp, false, 0u) == BQ28Z_HP_ABSENT);
    assert(bq28z_hotplug_step(&ctx, &hp, true, 10u) == BQ28Z_HP_DEBOUNCE);
    assert(bq28z_hotplug_step(&ctx, &hp, true, 40u) == BQ28Z_HP_DEBOUNCE);
    assert(bq28z_hotplug_step(&ctx, &hp, true, 65u) == BQ28Z_HP_PROBE);
    assert(bq28z_hotplug_step(&ctx, &hp, true, 70u) == BQ28Z_HP_ONLINE);

    /* Tiered polling */
    assert(bq28z_info_read_fast(&ctx, &fast) == BQ28Z_OK);
    assert(fast.voltage_mv == 7840u && fast.rsoc_pct == 78u && fast.charging_voltage_mv == 8400u);
    assert(bq28z_info_read_slow(&ctx, &slow) == BQ28Z_OK);
    assert(slow.device_type == 0x2610u && slow.fw_version == 0x0017u && slow.qmax_cell1_mah == 4400u);

    /* USB-PD fixed-point bridge */
    assert(bq28z_info_read_std(&ctx, &info) == BQ28Z_OK);
    assert(bq28z_info_read_ext_status(&ctx, &ext) == BQ28Z_OK);
    bq28z_pd_build_bcdb(&info, 7200u, 0x1234u, 0x5678u, &bcdb);
    bq28z_pd_pack_bcdb(&bcdb, bcdb_wire);
    /* 4400 mAh * 7200 mV = 31.68 Wh -> 317 (0.1 Wh) */
    assert(bcdb.design_cap_01wh == 317u);
    uint32_t bsdo_raw = bq28z_pd_build_bsdo(&info, 7200u, true, &bsdo);
    assert((bsdo_raw & 0x00000200u) != 0u); /* Present bit set */
    bq28z_pd_build_midb(&info, &ext, 0x1234u, 0x5678u, &midb);
    assert(midb.cycle_count == 12u && midb.cell_delta_mv == 0u);

    /* Detach resets cleanly to ABSENT */
    assert(bq28z_hotplug_step(&ctx, &hp, false, 100u) == BQ28Z_HP_ABSENT);
}


static size_t g_busy_tx_calls = 0u;
static size_t g_busy_tx_sent = 0u;
static size_t busy_once_tx(void *io_ctx, const uint8_t *data, size_t len) {
    (void)io_ctx;
    (void)data;
    g_busy_tx_calls += 1u;
    if (g_busy_tx_calls == 1u) {
        return 0u; /* Simulate USBD_BUSY on first attempt */
    }
    g_busy_tx_sent = len;
    return len;
}

static void test_adversarial_hardening_regressions(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_std_info_t info;
    uint8_t buf[64] = {0};

    mock_bq28z610_init(&dev, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);

    /* 1. Register 0x14/0x15/0x16 alignment check */
    assert(bq28z_info_read_std(&ctx, &info) == BQ28Z_OK);
    assert(info.charging_current_ma == 2000u);
    assert(info.charging_voltage_mv == 8400u);
    assert(info.avg_tte_min == 396u);

    /* 2. Fail-closed interlock when gauge does not ACK on 0x55 */
    dev.in_rom = true;
    uint32_t ilock = bq28z_interlock_check(&ctx, BQ28Z_OP_CLASS_DF_WRITE, true, NULL);
    assert((ilock & BQ28Z_ILOCK_BUS_FAULT) != 0u);
    assert((ilock & BQ28Z_ILOCK_SEC_INSUFFICIENT) != 0u);
    dev.in_rom = false;

    /* 3. Integer wrap-around bounds rejection */
    assert(bq28z_df_read(&ctx, 0x4000u, buf, (size_t)-1) == BQ28Z_ERR_INVALID_ARG);
    assert(bq28z_sec_unlock_full(&ctx, TEST_UNSEAL_KEY, TEST_FA_KEY) == BQ28Z_OK);
    assert(bq28z_rom_flash_begin(&ctx, true, true) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_DF, 0x4000u, buf, (size_t)-1) == BQ28Z_ERR_OUT_OF_RANGE);

    /* 4. Incomplete erase anti-brick guard: refuse FLASH_END when IF/IFIB erased but not written */
    memset(buf, 0xA5, 32u);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_DF, 0x4000u, buf, 32u) == BQ28Z_OK);
    assert(bq28z_rom_flash_end(&ctx, true) == BQ28Z_ERR_STATE);

    /* 5. 1-byte IFIB 0x5AAF signature interception + complete write + normal-mode exit verification */
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IF, 0x100000u, buf, 32u) == BQ28Z_OK);
    uint8_t sig_lo = 0xAFu;
    uint8_t sig_hi = 0x5Au;
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IFIB, 0x140000u, &sig_lo, 1u) == BQ28Z_OK);
    assert(bq28z_rom_flash_write(&ctx, BQ28Z_ROM_REGION_IFIB, 0x140001u, &sig_hi, 1u) == BQ28Z_OK);
    assert(dev.ifib[0] == 0xFFu && dev.ifib[1] == 0xFFu);
    assert(bq28z_rom_flash_end(&ctx, true) == BQ28Z_OK);
    assert(!dev.in_rom && dev.ifib[0] == 0xAFu && dev.ifib[1] == 0x5Au);

    /* 6. Session capability & max_payload enforcement + UNLOCK invalid mode */
    bq28z_proto_session_t sess;
    uint8_t arena[320];
    uint8_t resp[BQ28Z_PROTO_MAX_FRAME];
    bq28z_proto_frame_t req;
    memset(&req, 0, sizeof(req));
    bq28z_proto_session_init(&sess, arena, sizeof(arena));

    req.ver = BQ28Z_PROTO_VER;
    req.cmd = (uint8_t)BQ28Z_CMD_HANDSHAKE;
    req.seq = 1u;
    req.len = 6u;
    req.payload[0] = (uint8_t)BQ28Z_CAP_INFO;
    req.payload[4] = 64u;
    assert(bq28z_proto_dispatch_session(&ctx, &sess, &req, resp, sizeof(resp)) > 0u);
    assert(sess.active && sess.negotiated_max_payload == 64u);

    /* UNLOCK must be blocked because CAP_SECURITY was not negotiated */
    memset(&req, 0, sizeof(req));
    req.ver = BQ28Z_PROTO_VER;
    req.cmd = (uint8_t)BQ28Z_CMD_UNLOCK;
    req.seq = 2u;
    req.len = 9u;
    req.payload[8] = 3u;
    size_t rlen = bq28z_proto_dispatch_session(&ctx, &sess, &req, resp, sizeof(resp));
    assert(rlen >= 11u);
    int16_t st16 = (int16_t)((uint16_t)resp[7] | ((uint16_t)resp[8] << 8u));
    assert(st16 == (int16_t)BQ28Z_ERR_UNSUPPORTED);

    /* Invalid UNLOCK mode (99) rejected even without session */
    req.payload[8] = 99u;
    rlen = bq28z_proto_dispatch(&ctx, &req, resp, sizeof(resp));
    assert(rlen >= 11u);
    st16 = (int16_t)((uint16_t)resp[7] | ((uint16_t)resp[8] << 8u));
    assert(st16 == (int16_t)BQ28Z_ERR_INVALID_ARG);

    /* 7. Repeated 0xAA SOF resync + USB CDC USBD_BUSY retry */
    uint8_t wire[32];
    size_t wlen = bq28z_proto_encode((uint8_t)BQ28Z_CMD_PING, 0x55u, NULL, 0u, wire, sizeof(wire));
    assert(wlen > 0u);
    usb_cdc_service_t svc;
    g_busy_tx_calls = 0u;
    g_busy_tx_sent = 0u;
    usb_cdc_service_init(&svc, &ctx, busy_once_tx, NULL);
    uint8_t noise[3] = { 0x00u, 0xAAu, 0xAAu };
    assert(usb_cdc_service_rx_isr(&svc, noise, sizeof(noise)) == sizeof(noise));
    assert(usb_cdc_service_rx_isr(&svc, wire, wlen) == wlen);
    usb_cdc_service_poll(&svc);
    assert(g_busy_tx_calls == 1u && g_busy_tx_sent == 0u && svc.tx_pending_len > 0u);
    usb_cdc_service_poll(&svc);
    assert(g_busy_tx_calls == 2u && g_busy_tx_sent > 0u && svc.tx_pending_len == 0u);
}

static bool cap_last_frame(const cdc_cap_t *cap, bq28z_proto_frame_t *out) {
    bq28z_proto_parser_t rp;
    bq28z_proto_parser_init(&rp);
    for (size_t i = 0u; i < cap->len; ++i) {
        if (bq28z_proto_parser_feed(&rp, cap->tx[i], out)) { return true; }
    }
    return false;
}

static int16_t frame_status(const bq28z_proto_frame_t *f) {
    return (int16_t)((uint16_t)f->payload[0] | ((uint16_t)f->payload[1] << 8u));
}

static int g_mux_writes;
static int g_mux_recover_calls;
static uint8_t g_mux_last_mask;

static bq28z_status_t mux_stub_write(void *u, uint8_t addr7, const uint8_t *tx, size_t tx_len) {
    (void)u;
    if (addr7 == 0x70u && tx_len == 1u && tx) { g_mux_last_mask = tx[0]; g_mux_writes++; }
    return BQ28Z_OK;
}

static bq28z_status_t mux_stub_read(void *u, uint8_t addr7, uint8_t *rx, size_t rx_len) {
    (void)u; (void)addr7; (void)rx; (void)rx_len;
    return BQ28Z_OK;
}

static bq28z_status_t mux_stub_write_read(void *u, uint8_t addr7, const uint8_t *tx, size_t tx_len,
                                         uint8_t *rx, size_t rx_len) {
    (void)u; (void)addr7; (void)tx; (void)tx_len; (void)rx; (void)rx_len;
    return BQ28Z_OK;
}

static bq28z_status_t mux_stub_recover(void *u) {
    (void)u;
    g_mux_recover_calls++;
    return BQ28Z_OK;
}

/* Multi-slot hub: SELECT_SLOT (0x12) dispatch plus TCA9548A channel caching. */
static void test_multi_slot_hub_select_and_mux(void) {
    mock_bq28z610_t dev_a, dev_b;
    bq28z_hal_t hal_a, hal_b;
    bq28z_ctx_t ctx_a, ctx_b;
    bq28z_proto_session_t sess;
    uint8_t shared_arena[320];
    usb_cdc_service_t svc;
    cdc_cap_t cap = { {0}, 0u };
    bq28z_proto_frame_t rf;
    uint8_t req[32];
    uint8_t id = 0xFFu;
    size_t n;

    mock_bq28z610_init(&dev_a, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev_a, &hal_a);
    assert(bq28z_init(&ctx_a, &hal_a, NULL) == BQ28Z_OK);
    mock_bq28z610_init(&dev_b, TEST_UNSEAL_KEY, TEST_FA_KEY);
    mock_bq28z610_bind_hal(&dev_b, &hal_b);
    assert(bq28z_init(&ctx_b, &hal_b, NULL) == BQ28Z_OK);

    bq28z_proto_session_init(&sess, shared_arena, sizeof(shared_arena));
    usb_cdc_service_init(&svc, &ctx_a, cdc_cap_tx, &cap);
    usb_cdc_service_bind_session(&svc, &sess);
    assert(usb_cdc_service_slot_count(&svc) == 1u);
    assert(usb_cdc_service_active_slot(&svc) == 0u);

    /* Slot 1 registration is idempotent for the same context. */
    assert(usb_cdc_service_add_slot(&svc, &ctx_b, &id) == BQ28Z_OK && id == 1u);
    assert(usb_cdc_service_add_slot(&svc, &ctx_b, &id) == BQ28Z_OK && id == 1u);
    assert(usb_cdc_service_slot_count(&svc) == 2u);

    /* Session must be negotiated before slot switching is accepted. */
    uint8_t hs[6] = { 0x01u, 0x00u, 0x00u, 0x00u, 0x40u, 0x01u };
    cap.len = 0u;
    n = bq28z_proto_encode(BQ28Z_CMD_HANDSHAKE, 0x10u, hs, sizeof(hs), req, sizeof(req));
    assert(usb_cdc_service_rx_isr(&svc, req, n) == n);
    usb_cdc_service_poll(&svc);
    assert(sess.active);

    /* Query form: empty payload reports active slot and total count. */
    cap.len = 0u;
    n = bq28z_proto_encode(BQ28Z_CMD_SELECT_SLOT, 0x11u, NULL, 0u, req, sizeof(req));
    assert(usb_cdc_service_rx_isr(&svc, req, n) == n);
    usb_cdc_service_poll(&svc);
    assert(cap_last_frame(&cap, &rf));
    assert(rf.cmd == (uint8_t)(BQ28Z_CMD_SELECT_SLOT | BQ28Z_PROTO_RESP_MASK));
    assert(rf.seq == 0x11u && rf.len == 4u);
    assert(frame_status(&rf) == BQ28Z_OK);
    assert(rf.payload[2] == 0u && rf.payload[3] == 2u);

    /* Select form switches the dispatch target to slot 1. */
    uint8_t sel1 = 1u;
    cap.len = 0u;
    n = bq28z_proto_encode(BQ28Z_CMD_SELECT_SLOT, 0x12u, &sel1, 1u, req, sizeof(req));
    assert(usb_cdc_service_rx_isr(&svc, req, n) == n);
    usb_cdc_service_poll(&svc);
    assert(cap_last_frame(&cap, &rf));
    assert(rf.seq == 0x12u && rf.len == 4u);
    assert(frame_status(&rf) == BQ28Z_OK);
    assert(rf.payload[2] == 1u && rf.payload[3] == 2u);
    assert(usb_cdc_service_active_slot(&svc) == 1u);
    assert(svc.gauge == &ctx_b);

    /* Unknown slot id is rejected and the active slot stays unchanged. */
    uint8_t sel7 = 7u;
    cap.len = 0u;
    n = bq28z_proto_encode(BQ28Z_CMD_SELECT_SLOT, 0x13u, &sel7, 1u, req, sizeof(req));
    assert(usb_cdc_service_rx_isr(&svc, req, n) == n);
    usb_cdc_service_poll(&svc);
    assert(cap_last_frame(&cap, &rf));
    assert(frame_status(&rf) == BQ28Z_ERR_OUT_OF_RANGE);
    assert(usb_cdc_service_active_slot(&svc) == 1u);

    /* Oversized payload is a malformed request, not a range error. */
    uint8_t two[2] = { 0u, 1u };
    cap.len = 0u;
    n = bq28z_proto_encode(BQ28Z_CMD_SELECT_SLOT, 0x14u, two, sizeof(two), req, sizeof(req));
    assert(usb_cdc_service_rx_isr(&svc, req, n) == n);
    usb_cdc_service_poll(&svc);
    assert(cap_last_frame(&cap, &rf));
    assert(frame_status(&rf) == BQ28Z_ERR_INVALID_ARG);

    /* Direct API bounds and blocking-while-busy guard. */
    assert(usb_cdc_service_select_slot(&svc, 2u) == BQ28Z_ERR_OUT_OF_RANGE);

    /* TCA9548A adapter: one mux write per channel change, invalidate on recovery. */
    bq28z_i2c_mux_t mux;
    bq28z_i2c_mux_slot_t slot0, slot3, bad;
    bq28z_i2c_mux_init(&mux, 0x70u, mux_stub_write, mux_stub_read, mux_stub_write_read,
                      mux_stub_recover, NULL);
    bq28z_i2c_mux_slot_init(&slot0, &mux, 0u);
    bq28z_i2c_mux_slot_init(&slot3, &mux, 3u);
    g_mux_writes = 0;
    g_mux_recover_calls = 0;
    assert(bq28z_i2c_mux_write_read(&slot0, 0x55u, NULL, 0u, NULL, 0u) == BQ28Z_OK);
    assert(g_mux_writes == 1 && g_mux_last_mask == 0x01u);
    assert(bq28z_i2c_mux_write(&slot0, 0x55u, NULL, 0u) == BQ28Z_OK);
    assert(g_mux_writes == 1);
    assert(bq28z_i2c_mux_write(&slot3, 0x55u, NULL, 0u) == BQ28Z_OK);
    assert(g_mux_writes == 2 && g_mux_last_mask == 0x08u);
    assert(bq28z_i2c_mux_recover(&slot3) == BQ28Z_OK);
    assert(g_mux_recover_calls == 1);
    assert(bq28z_i2c_mux_write(&slot3, 0x55u, NULL, 0u) == BQ28Z_OK);
    assert(g_mux_writes == 3);
    bq28z_i2c_mux_slot_init(&bad, &mux, 9u);
    assert(bad.channel_mask == 0u);
    assert(bq28z_i2c_mux_write(&bad, 0x55u, NULL, 0u) == BQ28Z_ERR_INVALID_ARG);
    assert(bq28z_i2c_mux_read(NULL, 0x55u, NULL, 0u) == BQ28Z_ERR_INVALID_ARG);
}

int main(void) {
    printf("Full build sizeof(bq28z_ctx_t) = %zu bytes\n", sizeof(bq28z_ctx_t));
    RUN_TEST(test_sealed_full_telemetry);
    RUN_TEST(test_security_engine_timing_and_cooldown);
    RUN_TEST(test_full_7point_interlocks);
    RUN_TEST(test_nonblocking_async_state_machine);
    RUN_TEST(test_data_flash_and_key_update);
    RUN_TEST(test_rom_flash_power_interlock_and_recover);
    RUN_TEST(test_sw_i2c_clock_stretch_and_recovery);
    RUN_TEST(test_handshake_arena_and_usb_cdc);
    RUN_TEST(test_dual_slot_concurrency);
    RUN_TEST(test_multi_slot_hub_select_and_mux);
    RUN_TEST(test_tiered_polling_hotplug_and_pd_bridge);
    RUN_TEST(test_adversarial_hardening_regressions);
    printf("All %d C99 full-build test suites passed.\n", g_passed);
    return 0;
}
