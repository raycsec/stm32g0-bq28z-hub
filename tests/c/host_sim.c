#include "bq28z/bq28z.h"
#include "bq28z/bq28z_proto.h"
#include "mock_bq28z610.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define SIM_UNSEAL_KEY  0x12345678u
#define SIM_FA_KEY      0x9ABCDEF0u

int main(void) {
    mock_bq28z610_t dev;
    bq28z_hal_t hal;
    bq28z_ctx_t ctx;
    bq28z_proto_session_t session;
    bq28z_proto_parser_t parser;
    bq28z_proto_frame_t frame;
    uint8_t shared_arena[BQ28Z_PROTO_MAX_PAYLOAD];
    uint8_t resp[BQ28Z_PROTO_MAX_FRAME];
    int ch;

#ifdef _WIN32
    /* Prevent Windows text-mode stdio from treating 0x1A (Ctrl-Z) as EOF */
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif

    mock_bq28z610_init(&dev, SIM_UNSEAL_KEY, SIM_FA_KEY);
    mock_bq28z610_bind_hal(&dev, &hal);
    if (bq28z_init(&ctx, &hal, bq28z_profile_bq28z610_v017()) != BQ28Z_OK) {
        return 1;
    }
    bq28z_proto_session_init(&session, shared_arena, sizeof(shared_arena));
    bq28z_proto_parser_init(&parser);

    while ((ch = fgetc(stdin)) != EOF) {
        if (bq28z_proto_parser_feed(&parser, (uint8_t)ch, &frame)) {
            size_t n = bq28z_proto_dispatch_session(&ctx, &session, &frame, resp, sizeof(resp));
            if (n > 0u) {
                (void)fwrite(resp, 1u, n, stdout);
                (void)fflush(stdout);
            }
        }
    }
    return 0;
}
