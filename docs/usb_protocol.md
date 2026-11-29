# USB CDC Binary Wire Protocol (`libbq28z_proto` v1)

## Frame Format

All multi-byte integer fields are **little-endian**.

```text
+------+------+------+------+------+----------+-------------------+--------------+
| SOF0 | SOF1 | VER  | CMD  | SEQ  | LEN (2B) | PAYLOAD (0..MAX)  | CRC16 (2B)   |
+------+------+------+------+------+----------+-------------------+--------------+
| 0xAA | 0x55 | 0x01 |  u8  |  u8  |  u16 LE  |     bytes...      |   u16 LE     |
+------+------+------+------+------+----------+-------------------+--------------+
```

- **Dynamic `BQ28Z_PROTO_MAX_PAYLOAD`**: Scales automatically with compiled feature flags (`64 B` read-only telemetry, `160 B` with extended status / DF, `320 B` with ROM dump / flash).
- **CRC16-CCITT**: Polynomial `0x1021`, Init `0xFFFF`, MSB-first, no reflection, XorOut `0x0000`, computed over `[VER, CMD, SEQ, LEN_LO, LEN_HI, PAYLOAD...]`.
- **Responses**: `CMD_RESP = CMD | 0x80`, matching `SEQ`. Payload always starts with `status: i16 LE` (`0` = `BQ28Z_OK`, negative = `bq28z_status_t` error code).
- **Session Gating**: When `bq28z_proto_session_t` is bound via `bq28z_proto_dispatch_session()`, all commands except `PING` (`0x01`), `HANDSHAKE` (`0x10`), and `DISCONNECT` (`0x11`) require an active handshake (`BQ28Z_ERR_NO_SESSION = -17` otherwise) and are bounded by the negotiated capability bitmask and payload size.

## Command Table

| CMD | Name | Request Payload | Response Payload (after `status: i16`) |
|---|---|---|---|
| `0x01` | `PING` | *(empty)* | `proto_ver:u8, device_type:u16, fw_version:u16` |
| `0x02` | `GET_INFO` | *(empty)* | 46 B packed `bq28z_std_info_t` (23 × 16-bit LE) |
| `0x03` | `GET_EXT_STATUS` | *(empty)* | 127 B packed `bq28z_ext_status_t` (identity, flags, DA1/2, IT, strings) |
| `0x04` | `UNLOCK` | `unseal_key:u32, full_access_key:u32, mode:u8` (`1=unseal, 2=fa, 3=both`) | `sec_state:u8` |
| `0x05` | `SEAL` | *(empty)* | *(empty)* |
| `0x06` | `RESET` | *(empty)* | *(empty)* |
| `0x07` | `READ_DF` | `addr:u16, len:u16` (1..min(256, max_payload-2)) | `data[len]` |
| `0x08` | `WRITE_DF` | `addr:u16, data[1..min(256, max_payload-2)]` | *(empty)* |
| `0x09` | `SET_PARAM` | `param_id:u8, value:i32` | *(empty)* |
| `0x0A` | `ROM_DUMP` | `region:u8 (0=DF,1=IF,2=IFIB), offset:u32, len:u16 (1..min(256, max_payload-7))` | `region:u8, addr:u32, data[len]` |
| `0x0B` | `ROM_FLASH_BEGIN` | `erase_flags:u8` (`bit0=DF, bit1=IF`) | *(empty)* |
| `0x0C` | `ROM_FLASH_DATA` | `region:u8, addr:u32, data[1..min(256, max_payload-5)]` | *(empty)* |
| `0x0D` | `ROM_FLASH_END` | `exit_to_fw:u8` | *(empty)* |
| `0x0E` | `ROM_ABORT` | *(empty)* | *(empty)* |
| `0x0F` | `BUS_RECOVER` | `attempt_rom_exit:u8` | `in_rom:u8` |
| `0x10` | `HANDSHAKE` | `wanted_caps:u32, max_payload:u16` (optional) | `compiled_caps:u32, active_caps:u32, negotiated_max_payload:u16, arena_claimed:u16` |
| `0x11` | `DISCONNECT` | *(empty)* | *(empty)* |
| `0x12` | `SELECT_SLOT` | `slot_id:u8` *(optional; omit to query active slot & count)* | `active_slot:u8, slot_count:u8` |
