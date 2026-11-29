# Changelog

## [0.2.4] - 2026-11-29

### Added
- `test_multi_slot_hub_select_and_mux` covering `SELECT_SLOT` (`0x12`) query/select/reject paths, `usb_cdc_service_add_slot()` idempotency, slot count reporting, and TCA9548A channel caching with recovery invalidation. C99 suites now run 12 (was 11).

## [0.2.3] - 2026-11-29

### Added
- Multi-battery hub: `usb_cdc_service_add_slot()` / `usb_cdc_service_select_slot()` plus `BQ28Z_HUB_MAX_SLOTS` (default 4); `usb_cdc_service_poll()` now steps every non-dispatched slot on each superloop tick.
- `BQ28Z_CMD_SELECT_SLOT` (`0x12`) on the wire protocol, with `bq28z-cli slot [--select N]` and a global `--slot N` argument that pre-selects a slot before any command.
- Header-only I2C multiplexer adapter `include/bq28z/bq28z_i2c_mux.h` for TCA9548A/PCA9548A (2..8 fixed-address `bq28z610`/`620` slots on one bus) with channel caching and error-triggered cache invalidation.

### Changed
- `USB_CDC_RX_RING_SIZE` is overridable and now defaults to 512 B (saves 512 B SRAM, still holds one max-length ROM frame); `usb_cdc_service_t` fields are reordered by descending alignment to remove padding.
- Rust `Bq28zClient::select_slot()` returns a typed `SlotStatus { active_slot, slot_count }`; `SELECT_SLOT` is treated as non-idempotent so it is never silently retried.

### Fixed
- `BQ28Z_USE_HW_CRC` now honours `-DBQ28Z_USE_HW_CRC=OFF` on STM32G0B1 targets. The previous generator expression only defined the macro when ON, so `bq28z_config.h` fell back to its `STM32G0B1xx` default of 1 and the hardware CRC path was silently kept.
- Restored the v0.2.1 and v0.2.2 CHANGELOG entries that were missing from this source snapshot, and regenerated `client/Cargo.lock` plus `examples/rust_sdk_usage/Cargo.lock`.

## [0.2.2] - 2026-11-29

### Added
- Non-blocking async protocol dispatch (`bq28z_proto_dispatch_start()` / `bq28z_proto_dispatch_poll()`) so long-running `GET_INFO`, unlock, Data Flash and ROM commands no longer stall the USB CDC superloop; all state is caller-owned in `bq28z_proto_async_t`.
- Drop-in STM32CubeMX USB CDC bridge `examples/c_stm32g0b1_firmware/usbd_cdc_if_hooks.c/.h`, enabled with `-DBQ28Z_BUILD_STM32G0_APP=ON -DBQ28Z_PROVIDE_USBD_CDC_HOOKS=ON`; `app_usb_cdc_reset_callback()` clears pending TX on USB reset or deinit.
- Co-operative I2C DMA yield hook `bq28z_hw_i2c_set_yield()` plus the `app_pd_service_poll()` weak hook in the firmware example, keeping USB-PD (UCPD) servicing responsive during gauge transactions.

### Changed
- ROM entry (`bq28z_rom_dump_start()` / `bq28z_rom_flash_begin_start()`) is split into `rom_enter_async_begin()` / `rom_enter_async_step()`, removing the last blocking wait from the FSM (internal steps `0x80` / `0x81`).
- STM32G0B1 I2C2 kernel clock defaults to HSI16 (16 MHz): `I2C_TIMINGR = 0x30420F13`, `TIMEOUTR` cap raised to 524.3 ms, MSP programs `RCC_I2C2CLKSOURCE_HSI`.
- Default I2C2 DMA moved to `DMA1_Channel6` / `DMA1_Channel7` with the shared `DMA1_Ch4_7_...` IRQ so channels 1-5 stay available for UCPD.
- `tx_pending_len` is now `volatile`, and the USB reset versus `tx_in_flight` race is handled explicitly in `usb_cdc_service_poll()`.

## [0.2.1] - 2026-11-29

### Fixed
- Hardened public entry points: `bq28z_df_read_start` / `bq28z_df_write_start` / `bq28z_rom_dump_start` now reject an uninitialised context through `bq28z_ctx_is_valid()`, and `bq28z_init()` additionally validates `normal_addr7`, `rom_addr7` and a 5-bit-safe `op_status_sec_shift`.
- `cargo fmt` clean across the workspace and both `Cargo.lock` files committed for reproducible builds; `repository` metadata wired into `bq28z-core`, `bq28z-cli` and the Rust SDK example.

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

## [0.1.0] - 2026-11-29

### Added
- Clean-room ISO C99 embedded library `libbq28z` (`bq28z::core`) with zero dynamic allocation, fixed-point telemetry, custom two-stage security engine, Data Flash read/write/param engine, and fail-safe ROM mode flasher/dumper.
- First-class verified profile for TI `bq28z610` Firmware `v0.17` (Build 22) plus extensible `bq28z_chip_profile_t` / `chip_profiles.json` multi-chip architecture.
- Compact zero-copy CRC16-CCITT binary wire protocol `libbq28z_proto` (`bq28z::proto`).
- STM32G0B1 port (`port_stm32g0b1`) with 100 kHz Hardware I2C (`I2C_NOSTRETCH_DISABLE`, hardware TIMEOUTR <= 174.8 ms + 500 ms software watchdog, 9-clock recovery), Software Bit-Bang I2C (with clock stretching & 9-clock recovery), and crystal-less `HSI48 + CRS` `USB_DRD_FS` CDC service.
- Reusable Rust library crate `bq28z-core` (pluggable `Transport`, generic Motorola SREC parser/encoder/analyzer, FlashStream parser/converter, `ProfileRegistry`, typed `Bq28zClient`) and `bq28z-cli`.
- Mock `bq28z610 v0.17` I2C/ROM slave simulator, C99 unit tests, `bq28z_host_sim`, Python wire E2E suite, and GitHub Actions CI workflow.
