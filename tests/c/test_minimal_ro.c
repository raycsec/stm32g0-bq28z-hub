#include "bq28z/bq28z.h"
#include "bq28z/bq28z_proto.h"
#include "mock_bq28z610.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_std_info_t info;
    bq28z_proto_frame_t req;
    uint8_t resp[BQ28Z_PROTO_MAX_FRAME];
    bq28z_proto_parser_t rp;
    bq28z_proto_frame_t rf;

    printf("Minimal read-only build sizeof(bq28z_ctx_t) = %zu bytes, MAX_PAYLOAD = %u bytes\n",
           sizeof(bq28z_ctx_t), (unsigned)BQ28Z_PROTO_MAX_PAYLOAD);
    assert(bq28z_get_compiled_caps() == (BQ28Z_CAP_INFO | BQ28Z_CAP_NONBLOCKING));

    mock_bq28z610_init(&dev, 0x12345678u, 0x9ABCDEF0u);
    mock_bq28z610_bind_hal(&dev, &hal);
    assert(bq28z_init(&ctx, &hal, NULL) == BQ28Z_OK);
    assert(bq28z_info_read_std(&ctx, &info) == BQ28Z_OK);
    assert(info.voltage_mv == 7840u && info.rsoc_pct == 78u);

    /* Disabled ROM/DF-write/Unlock commands must cleanly return BQ28Z_ERR_UNSUPPORTED (-13) */
    const uint8_t disabled_cmds[4] = {
        BQ28Z_CMD_UNLOCK, BQ28Z_CMD_WRITE_DF, BQ28Z_CMD_ROM_DUMP, BQ28Z_CMD_ROM_FLASH_BEGIN
    };
    for (size_t i = 0u; i < 4u; ++i) {
        req.ver = BQ28Z_PROTO_VER;
        req.cmd = disabled_cmds[i];
        req.seq = (uint8_t)(i + 1u);
        req.len = 0u;
        size_t n = bq28z_proto_dispatch(&ctx, &req, resp, sizeof(resp));
        assert(n > 0u);
        bq28z_proto_parser_init(&rp);
        bool ok = false;
        for (size_t k = 0u; k < n; ++k) {
            if (bq28z_proto_parser_feed(&rp, resp[k], &rf)) { ok = true; }
        }
        assert(ok);
        int16_t st = (int16_t)((uint16_t)rf.payload[0] | ((uint16_t)rf.payload[1] << 8u));
        assert(st == BQ28Z_ERR_UNSUPPORTED);
    }

    printf("[PASS] Minimal read-only build verified (0 write/ROM code compiled).\n");
    return 0;
}
