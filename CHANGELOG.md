# Changelog

## [0.1.0] - 2026-11-29

### Added
- Clean-room ISO C99 embedded library `libbq28z` (`bq28z::core`) with zero dynamic allocation, fixed-point telemetry, custom two-stage security engine, Data Flash read/write/param engine, and fail-safe ROM mode flasher/dumper.
- First-class verified profile for TI `bq28z610` Firmware `v0.17` (Build 22) plus extensible `bq28z_chip_profile_t` / `chip_profiles.json` multi-chip architecture.
- Compact zero-copy CRC16-CCITT binary wire protocol `libbq28z_proto` (`bq28z::proto`).
- STM32G0B1 port (`port_stm32g0b1`) with 100 kHz Hardware I2C (`I2C_NOSTRETCH_DISABLE`, >= 500 ms timeout, 9-clock recovery), Software Bit-Bang I2C (with clock stretching & 9-clock recovery), and crystal-less `HSI48 + CRS` `USB_DRD_FS` CDC service.
- Reusable Rust library crate `bq28z-core` (pluggable `Transport`, generic Motorola SREC parser/encoder/analyzer, FlashStream parser/converter, `ProfileRegistry`, typed `Bq28zClient`) and `bq28z-cli`.
- Mock `bq28z610 v0.17` I2C/ROM slave simulator, C99 unit tests, `bq28z_host_sim`, Python wire E2E suite, and GitHub Actions CI workflow.
