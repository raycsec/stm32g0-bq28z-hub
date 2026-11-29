#include "bq28z/bq28z_api.h"
#include "mock_bq28z610.h"
#include <stdio.h>

/* Demonstrates 100% non-blocking two-stage unlock -> DF read/write -> verify -> seal.
 * Runtime keys are supplied via arguments/config; never hardcode OEM keys. */
static bq28z_status_t drive_nonblocking(bq28z_ctx_t *ctx, mock_bq28z610_t *sim) {
    bq28z_status_t st = BQ28Z_IN_PROGRESS;
    while (st == BQ28Z_IN_PROGRESS) {
        sim->tick_ms += 1u;
        st = bq28z_poll(ctx, sim->tick_ms);
    }
    return st;
}

int main(void) {
    const uint32_t runtime_unseal_key = 0x12345678u;
    const uint32_t runtime_fa_key     = 0x9ABCDEF0u;
    mock_bq28z610_t sim;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    uint8_t old_cc[2] = {0};
    uint8_t new_cc[2] = { 0x2Au, 0x00u }; /* Cycle Count = 42 */
    uint8_t rb_cc[2]  = {0};

    mock_bq28z610_init(&sim, runtime_unseal_key, runtime_fa_key);
    mock_bq28z610_bind_hal(&sim, &hal);
    if (bq28z_init(&ctx, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) { return 1; }

    /* Step 1: Non-blocking two-stage unlock (UNSEAL + FULL_ACCESS) */
    if (bq28z_sec_unlock_start(&ctx, runtime_unseal_key, runtime_fa_key, 3u) != BQ28Z_IN_PROGRESS ||
        drive_nonblocking(&ctx, &sim) != BQ28Z_OK) {
        return 2;
    }

    /* Step 2: Non-blocking Data Flash read (0x4240 Cycle Count) */
    if (bq28z_df_read_start(&ctx, 0x4240u, old_cc, 2u) != BQ28Z_IN_PROGRESS ||
        drive_nonblocking(&ctx, &sim) != BQ28Z_OK) {
        return 3;
    }

    /* Step 3: Non-blocking Data Flash write + 100 ms commit + automatic read-back verify */
    if (bq28z_df_write_start(&ctx, 0x4240u, new_cc, 2u) != BQ28Z_IN_PROGRESS ||
        drive_nonblocking(&ctx, &sim) != BQ28Z_OK) {
        return 4;
    }

    if (bq28z_df_read_start(&ctx, 0x4240u, rb_cc, 2u) != BQ28Z_IN_PROGRESS ||
        drive_nonblocking(&ctx, &sim) != BQ28Z_OK) {
        return 5;
    }

    /* Step 4: Non-blocking Seal */
    if (bq28z_sec_seal_start(&ctx) != BQ28Z_IN_PROGRESS ||
        drive_nonblocking(&ctx, &sim) != BQ28Z_OK) {
        return 6;
    }

    printf("DF CycleCount updated non-blocking: %u -> %u (re-sealed)\n",
           (unsigned)(old_cc[0] | ((uint16_t)old_cc[1] << 8u)),
           (unsigned)(rb_cc[0] | ((uint16_t)rb_cc[1] << 8u)));
    return 0;
}
