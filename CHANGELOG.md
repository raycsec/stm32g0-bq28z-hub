# Changelog

## [0.2.0] - 2026-11-29

### Added
- 100% non-blocking `bq28z_poll(ctx, now_ms)` state machine across telemetry, security, Data Flash, and ROM engines (zero `delay_ms()` calls in `src/`).
- Tagged-union active-mode overlay, 40 B aligned shared scratchpad, handshake-activated session arena, and half-duplex in-place RX/TX buffer reuse.
- Compile-time `#error` dependency interlocks, 7-point runtime `bq28z_interlock_check()`, tiered fast/slow telemetry polling, hot-plug state machine, and header-only fixed-point USB-PD `BCDB`/`BSDO`/`MIDB` bridge (`bq28z_pd_bridge.h`).
- STM32G0B1 hardware `CRC` unit offload (`BQ28Z_USE_HW_CRC`) and DMA-driven non-blocking `I2C2`/`I2C3` backend.
- Dual-slot concurrency tests (ASan/UBSan clean) and 5 compilable examples under `examples/` (3 host C99 examples, 1 STM32G0B1 firmware example, and 1 Rust SDK example).

### Fixed
- Stripped `-DNDEBUG` in `tests/c/CMakeLists.txt` so `assert()` remains active in Release builds.
- Hoisted `mock_bq28z610` with exported `PUBLIC` include directory to root `CMakeLists.txt` for `BQ28Z_BUILD_TESTS=OFF` example builds.
- Enabled binary stdio (`_setmode(_O_BINARY)`) on Windows in `tests/c/host_sim.c` to prevent `0x1A` EOF truncation.
- Resolved Rust `clippy -D warnings` lints (`is_multiple_of`, redundant `& 0xFF`, `std::io::Error::other`) and added `libudev-dev` to CI.
- Hardened public entry points: `bq28z_df_read_start` / `bq28z_df_write_start` / `bq28z_rom_dump_start` now reject an uninitialised context through `bq28z_ctx_is_valid()`, and `bq28z_init()` additionally validates `normal_addr7`, `rom_addr7` and a 5-bit-safe `op_status_sec_shift`.
- `cargo fmt` clean across the workspace and both `Cargo.lock` files committed for reproducible builds; `repository` metadata wired into `bq28z-core`, `bq28z-cli` and the Rust SDK example.

## [0.1.0] - 2026-11-29

### Added
- Clean-room ISO C99 embedded library `libbq28z` (`bq28z::core`) with zero dynamic allocation, fixed-point telemetry, custom two-stage security engine, Data Flash read/write/param engine, and fail-safe ROM mode flasher/dumper.
- First-class verified profile for TI `bq28z610` Firmware `v0.17` (Build 22) plus extensible `bq28z_chip_profile_t` / `chip_profiles.json` multi-chip architecture.
- Compact zero-copy CRC16-CCITT binary wire protocol `libbq28z_proto` (`bq28z::proto`).
- STM32G0B1 port (`port_stm32g0b1`) with 100 kHz Hardware I2C (`I2C_NOSTRETCH_DISABLE`, hardware TIMEOUTR <= 174.8 ms + 500 ms software watchdog, 9-clock recovery), Software Bit-Bang I2C (with clock stretching & 9-clock recovery), and crystal-less `HSI48 + CRS` `USB_DRD_FS` CDC service.
- Reusable Rust library crate `bq28z-core` (pluggable `Transport`, generic Motorola SREC parser/encoder/analyzer, FlashStream parser/converter, `ProfileRegistry`, typed `Bq28zClient`) and `bq28z-cli`.
- Mock `bq28z610 v0.17` I2C/ROM slave simulator, C99 unit tests, `bq28z_host_sim`, Python wire E2E suite, and GitHub Actions CI workflow.
