# Changelog

## [0.2.0] - 2026-11-29

### Added
- Feature gating via `BQ28Z_ENABLE_*` CMake options with a dedicated stripped
  read-only build target verified in CI (`build_ro`, `-DBQ28Z_BUILD_TESTS=OFF`).
- Dual-slot safety: two-phase `0x5AAF` IFIB commit, `BQ28Z_ENABLE_ROM_DUMP` /
  `BQ28Z_ENABLE_ROM_FLASH` interlock checks, and abort/recover paths.
- `examples/` — three compilable targets (`c_minimal_readonly`,
  `c_unlock_df_edit`, `c_stm32g0b1_usb_hub`) plus a Rust SDK usage sample.
- Public headers split into `include/bq28z/` (`bq28z_api.h`, `bq28z_config.h`,
  `bq28z_endian.h`, `bq28z_interlock.h`, `bq28z_pd_bridge.h`), sources in `src/`,
  STM32G0B1 port moved to `port/stm32g0b1/`.
- Kept binary-wire simulator on Windows and POSIX (`host_sim` forces binary
  stdio so `0x1A` in a payload is no longer treated as EOF).
- Deployment-oriented README/README_CN rewrite.

### Fixed
- `-DNDEBUG` from Release builds silently disabled all `assert()`-based C99
  tests; stripped from the test target so the suite always runs live.
- `mock_bq28z610` was defined under `tests/c` only, breaking examples when
  `-DBQ28Z_BUILD_TESTS=OFF`; hoisted to the root CMakeLists.
- rustfmt/clippy `-D warnings` violations (`is_multiple_of`, identity `& 0xFF`,
  `std::io::Error::other`).

## [0.1.0] - 2026-11-29

### Added
- Clean-room ISO C99 embedded library `libbq28z` (`bq28z::core`) with zero dynamic allocation, fixed-point telemetry, custom two-stage security engine, Data Flash read/write/param engine, and fail-safe ROM mode flasher/dumper.
- First-class verified profile for TI `bq28z610` Firmware `v0.17` (Build 22) plus extensible `bq28z_chip_profile_t` / `chip_profiles.json` multi-chip architecture.
- Compact zero-copy CRC16-CCITT binary wire protocol `libbq28z_proto` (`bq28z::proto`).
- STM32G0B1 port (`port_stm32g0b1`) with 100 kHz Hardware I2C (`I2C_NOSTRETCH_DISABLE`, >= 500 ms timeout, 9-clock recovery), Software Bit-Bang I2C (with clock stretching & 9-clock recovery), and crystal-less `HSI48 + CRS` `USB_DRD_FS` CDC service.
- Reusable Rust library crate `bq28z-core` (pluggable `Transport`, generic Motorola SREC parser/encoder/analyzer, FlashStream parser/converter, `ProfileRegistry`, typed `Bq28zClient`) and `bq28z-cli`.
- Mock `bq28z610 v0.17` I2C/ROM slave simulator, C99 unit tests, `bq28z_host_sim`, Python wire E2E suite, and GitHub Actions CI workflow.
