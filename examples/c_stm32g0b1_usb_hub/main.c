#include "bq28z/bq28z.h"
#include "bq28z/bq28z_proto.h"
#include "usb_cdc_service.h"
#include "mock_bq28z610.h"
#include <stdio.h>
#include <string.h>

/* Host/CI simulation demo of non-blocking USB CDC hub integration (mock_bq28z610).
 * For real STM32G0B1 + CubeMX ST USB Device middleware firmware, see examples/c_stm32g0b1_firmware/. */
typedef struct {
    uint8_t buf[BQ28Z_PROTO_MAX_FRAME];
    size_t  len;
} tx_capture_t;

static size_t hub_tx(void *io, const uint8_t *data, size_t len) {
    tx_capture_t *cap = (tx_capture_t *)io;
    if (len <= sizeof(cap->buf)) {
        memcpy(cap->buf, data, len);
        cap->len = len;
    }
    return len;
}

static int send_and_check(usb_cdc_service_t *svc, mock_bq28z610_t *sim, tx_capture_t *cap,
                          uint8_t cmd, uint8_t seq, const uint8_t *pay, uint16_t plen) {
    uint8_t req[BQ28Z_PROTO_MAX_FRAME];
    bq28z_proto_parser_t rp;
    bq28z_proto_frame_t rf;
    size_t n = bq28z_proto_encode(cmd, seq, pay, plen, req, sizeof(req));
    if (n == 0u) {
        return -98;
    }
    cap->len = 0u;
    (void)usb_cdc_service_rx_isr(svc, req, n);
    for (uint32_t step = 0u; step < 5000u && cap->len == 0u; ++step) {
        (void)bq28z_poll(svc->gauge, sim->tick_ms);
        usb_cdc_service_poll(svc);
        if (cap->len == 0u) { sim->tick_ms += 1u; }
    }
    bq28z_proto_parser_init(&rp);
    for (size_t i = 0u; i < cap->len; ++i) {
        if (bq28z_proto_parser_feed(&rp, cap->buf[i], &rf)) {
            if (rf.len < 2u) {
                return -97;
            }
            int16_t st = (int16_t)((uint16_t)rf.payload[0] | ((uint16_t)rf.payload[1] << 8u));
            return (int)st;
        }
    }
    return -99;
}

int main(void) {
    static uint8_t shared_arena[320];
    mock_bq28z610_t sim;
    bq28z_hal_t hal;
    bq28z_ctx_t gauge;
    bq28z_proto_session_t session;
    usb_cdc_service_t cdc_svc;
    tx_capture_t cap = { {0}, 0u };

    usb_cdc_clock_init_hsi48_crs();
    mock_bq28z610_init(&sim, 0x12345678u, 0x9ABCDEF0u);
    mock_bq28z610_bind_hal(&sim, &hal);
    if (bq28z_init(&gauge, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) { return 1; }

    bq28z_proto_session_init(&session, shared_arena, sizeof(shared_arena));
    usb_cdc_service_init(&cdc_svc, &gauge, hub_tx, &cap);
    usb_cdc_service_bind_session(&cdc_svc, &session);

    /* Handshake claims shared arena dynamically */
    uint8_t hs[6] = { 0xFFu, 0x00u, 0x00u, 0x00u, 0x40u, 0x01u };
    if (send_and_check(&cdc_svc, &sim, &cap, BQ28Z_CMD_HANDSHAKE, 1u, hs, 6u) != 0) { return 2; }
    if (send_and_check(&cdc_svc, &sim, &cap, BQ28Z_CMD_GET_INFO, 2u, NULL, 0u) != 0) { return 3; }

    /* Unlock & verify power_is_safe() interlock blocks unsafe ROM flash */
    uint8_t uk[9] = { 0x78u, 0x56u, 0x34u, 0x12u, 0xF0u, 0xDEu, 0xBCu, 0x9Au, 3u };
    if (send_and_check(&cdc_svc, &sim, &cap, BQ28Z_CMD_UNLOCK, 3u, uk, 9u) != 0) { return 4; }
    sim.power_safe = false;
    uint8_t erase_flags = 0x03u;
    if (send_and_check(&cdc_svc, &sim, &cap, BQ28Z_CMD_ROM_FLASH_BEGIN, 4u, &erase_flags, 1u) != BQ28Z_ERR_POWER_UNSAFE) {
        return 5;
    }
    sim.power_safe = true;

    /* Disconnect releases & zeroes shared arena */
    if (send_and_check(&cdc_svc, &sim, &cap, BQ28Z_CMD_DISCONNECT, 5u, NULL, 0u) != 0) { return 6; }
    printf("STM32G0B1 USB CDC hub example passed (arena claimed after disconnect = %zu B)\n",
           session.arena_claimed);
    return 0;
}
