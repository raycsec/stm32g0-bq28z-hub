#ifndef BQ28Z_PROTO_H
#define BQ28Z_PROTO_H

#include "bq28z.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BQ28Z_PROTO_SOF0         0xAAu
#define BQ28Z_PROTO_SOF1         0x55u
#define BQ28Z_PROTO_VER          0x01u
#define BQ28Z_PROTO_HDR_LEN      7u
#define BQ28Z_PROTO_CRC_LEN      2u
#define BQ28Z_PROTO_MAX_FRAME    (BQ28Z_PROTO_HDR_LEN + BQ28Z_PROTO_MAX_PAYLOAD + BQ28Z_PROTO_CRC_LEN)
#define BQ28Z_PROTO_RESP_MASK    0x80u

typedef enum {
    BQ28Z_CMD_PING            = 0x01u,
    BQ28Z_CMD_GET_INFO        = 0x02u,
    BQ28Z_CMD_GET_EXT_STATUS  = 0x03u,
    BQ28Z_CMD_UNLOCK          = 0x04u,
    BQ28Z_CMD_SEAL            = 0x05u,
    BQ28Z_CMD_RESET           = 0x06u,
    BQ28Z_CMD_READ_DF         = 0x07u,
    BQ28Z_CMD_WRITE_DF        = 0x08u,
    BQ28Z_CMD_SET_PARAM       = 0x09u,
    BQ28Z_CMD_ROM_DUMP        = 0x0Au,
    BQ28Z_CMD_ROM_FLASH_BEGIN = 0x0Bu,
    BQ28Z_CMD_ROM_FLASH_DATA  = 0x0Cu,
    BQ28Z_CMD_ROM_FLASH_END   = 0x0Du,
    BQ28Z_CMD_ROM_ABORT       = 0x0Eu,
    BQ28Z_CMD_BUS_RECOVER     = 0x0Fu,
    BQ28Z_CMD_HANDSHAKE       = 0x10u,
    BQ28Z_CMD_DISCONNECT      = 0x11u,
    BQ28Z_CMD_SELECT_SLOT     = 0x12u
} bq28z_proto_cmd_t;

typedef struct {
    uint8_t  ver;
    uint8_t  cmd;
    uint8_t  seq;
    uint16_t len;
    uint8_t  payload[BQ28Z_PROTO_MAX_PAYLOAD];
} bq28z_proto_frame_t;

typedef struct {
    uint16_t idx;
    uint16_t expected_len;
    uint8_t  state;
    uint8_t  raw[BQ28Z_PROTO_MAX_FRAME];
} bq28z_proto_parser_t;

/* Handshake-activated session: zero working arena claimed until HANDSHAKE succeeds */
typedef struct {
    uint8_t *shared_arena;
    size_t   arena_cap;
    size_t   arena_claimed;
    uint32_t negotiated_caps;
    uint16_t negotiated_max_payload;
    bool     active;
} bq28z_proto_session_t;

uint16_t bq28z_proto_crc16(const uint8_t *data, size_t len);
void bq28z_proto_session_init(bq28z_proto_session_t *sess,
                              uint8_t *shared_arena, size_t arena_cap);
void bq28z_proto_session_release(bq28z_proto_session_t *sess);
void bq28z_proto_parser_init(bq28z_proto_parser_t *p);
bool bq28z_proto_parser_feed(bq28z_proto_parser_t *p, uint8_t byte,
                             bq28z_proto_frame_t *out_frame);
size_t bq28z_proto_encode(uint8_t cmd, uint8_t seq,
                          const uint8_t *payload, uint16_t payload_len,
                          uint8_t *out_buf, size_t out_cap);
size_t bq28z_proto_dispatch_session(bq28z_ctx_t *ctx, bq28z_proto_session_t *sess,
                                    const bq28z_proto_frame_t *req,
                                    uint8_t *resp_buf, size_t resp_cap);
/* Non-blocking async protocol dispatch state (caller-owned, zero mutable globals) */
typedef struct {
    size_t           data_len;
    uint32_t         dump_start_addr;
    uint16_t         max_pay;
    uint16_t         expected_len;
    int16_t          saved_status;
    uint8_t          req_cmd;
    uint8_t          req_seq;
    uint8_t          active;
    uint8_t          phase;
    uint8_t          dump_region;
    union {
        bq28z_std_info_t std_info;
        uint8_t          data[BQ28Z_PROTO_MAX_PAYLOAD];
    } u;
} bq28z_proto_async_t;

void bq28z_proto_async_init(bq28z_proto_async_t *async);
bq28z_status_t bq28z_proto_dispatch_start(bq28z_ctx_t *ctx,
                                          bq28z_proto_session_t *sess,
                                          bq28z_proto_async_t *async,
                                          const bq28z_proto_frame_t *req,
                                          uint8_t *resp_buf, size_t resp_cap,
                                          size_t *resp_len_out);
bq28z_status_t bq28z_proto_dispatch_poll(bq28z_ctx_t *ctx,
                                         bq28z_proto_async_t *async,
                                         uint8_t *resp_buf, size_t resp_cap,
                                         size_t *resp_len_out);
size_t bq28z_proto_dispatch(bq28z_ctx_t *ctx, const bq28z_proto_frame_t *req,
                            uint8_t *resp_buf, size_t resp_cap);

#ifdef __cplusplus
}
#endif

#endif
