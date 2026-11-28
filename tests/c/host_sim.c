#include "bq28z.h"
#include "bq28z_proto.h"
#include "mock_bq28z610.h"
#include <stdio.h>
#include <stdlib.h>

#define SIM_UNSEAL_KEY  0x12345678u
#define SIM_FA_KEY      0x9ABCDEF0u

int main(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_proto_parser_t parser;
    bq28z_proto_frame_t frame;
    uint8_t resp[BQ28Z_PROTO_MAX_FRAME];
    int ch;

    mock_bq28z610_init(&dev, SIM_UNSEAL_KEY, SIM_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    if (bq28z_init(&ctx, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) {
        return 1;
    }
    bq28z_proto_parser_init(&parser);

    while ((ch = fgetc(stdin)) != EOF) {
        if (bq28z_proto_parser_feed(&parser, (uint8_t)ch, &frame)) {
            size_t n = bq28z_proto_dispatch(&ctx, &frame, resp, sizeof(resp));
            if (n > 0u) {
                (void)fwrite(resp, 1u, n, stdout);
                (void)fflush(stdout);
            }
        }
    }
    return 0;
}
