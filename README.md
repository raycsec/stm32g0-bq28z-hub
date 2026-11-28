# stm32g0-bq28z-hub

[English](README.md) | [简体中文](README_CN.md)

[![CI](https://github.com/example/stm32g0-bq28z-hub/actions/workflows/ci.yml/badge.svg)](https://github.com/example/stm32g0-bq28z-hub/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C99](https://img.shields.io/badge/Embedded-ISO%20C99-00599C.svg)](firmware/libbq28z)
[![Rust](https://img.shields.io/badge/Host-Rust%202021-DEA584.svg)](client)

Production-grade, clean-room, dual-end embedded **C99** + **Rust** library and STM32G0B1 USB CDC hub for Texas Instruments battery fuel gauges, featuring **first-class verified support for `bq28z610` Firmware `v0.17` (Build 22)** and a profile-driven multi-chip architecture for extensible gauge communication, SREC analysis, and FlashStream conversion.

## Architecture Overview

- **Zero Raw I2C Passthrough**: Every SMBus/I2C transaction, MAC checksum (`0x3E`/`0x60`/`0x61`), two-stage unlock timing window (`< 4 s`), and ROM mode sequence executes natively inside `libbq28z` on STM32G0B1.
- **Dynamic SREC & FlashStream Engine in Rust**: `bq28z-core` handles generic Motorola S-record (`S0/S1/S2/S3/S7/S8/S9`) parsing, encoding, region analysis, FlashStream (`.bq.fs`/`.df.fs`) parsing/generation, and profile-driven chunking; the MCU streams raw binary blocks only.
- **Ultra-Low-Overhead Cortex-M0+ C99**: Zero `malloc`/`free`, pure fixed-point integer telemetry (mV, mA, 0.1 K, mAh, cWh), zero-copy streaming callbacks, static ring buffers, and deterministic state machines.
- **Extensible Multi-Chip Registry**: Chip registers, Data Flash offsets, and ROM geometry are abstracted behind `bq28z_chip_profile_t` (C) and `chip_profiles.json` (Rust).

## Repository Layout

```text
.
├── CMakeLists.txt
├── firmware/
│   ├── libbq28z/          # Hardware-agnostic ISO C99 library (bq28z::core)
│   ├── libbq28z_proto/    # Compact CRC16-CCITT binary wire protocol (bq28z::proto)
│   └── port_stm32g0b1/    # STM32G0B1 HW I2C + SW Bit-Bang I2C + Crystal-less USB CDC
├── client/
│   ├── Cargo.toml
│   └── crates/
│       ├── bq28z-core/    # Reusable Rust library (Transport, SREC, FlashStream, Profile, Client)
│       └── bq28z-cli/     # CLI built strictly on bq28z-core
├── tests/
│   ├── c/                 # Mock bq28z610 v0.17 simulator, C99 unit tests, bq28z_host_sim
│   └── e2e_wire_test.py   # Binary wire-protocol E2E harness
└── docs/
    ├── usb_protocol.md
    └── rom_protocol.md
```

## STM32G0B1 Hardware Wiring & Configuration

| Signal | STM32G0B1 Pin (Default) | Notes |
|---|---|---|
| `I2C1_SCL` | `PB6` (Open-Drain + Pull-up) | 100 kHz (`I2C_TIMINGR = 0xB0420F13` @ 48 MHz), `I2C_NOSTRETCH_DISABLE`, timeout >= 500 ms |
| `I2C1_SDA` | `PB7` (Open-Drain + Pull-up) | Supports compile-time switch to SW Bit-Bang (`-DBQ28Z_USE_SW_I2C=1`) with clock stretching |
| `USB_DM / DP` | `PA11 / PA12` | Internal `USB_DRD_FS` PHY, crystal-less `HSI48` trimmed via `CRS` (USB SOF). On 32-pin packages, set `STM32G0_REMAP_PA11_PA12` per pinout |
| `PRES` | `PB0` (`GPIO_MODE_OUTPUT_OD`) | Host-side open-drain pack wake control (note: `bq28z610` itself has no PRES pin; released Hi-Z during flash) |
| `PWR_GOOD` | `PB1` (Input) | Power-rail monitor gating DF/ROM erase and write operations |

## Quick Start

### 1. Build & Test C99 Libraries + Mock Simulator

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### 2. Build & Test Rust Workspace (with C↔Rust E2E)

```bash
cd client
cargo fmt --check
cargo clippy --workspace --all-targets -- -D warnings
BQ28Z_HOST_SIM_BIN=../build/tests/c/bq28z_host_sim cargo test --workspace
```

### 3. CLI Usage Examples

```bash
# List available serial ports
bq28z-cli ports

# Read full unauthenticated (SEALED) standard telemetry & extended MAC status
bq28z-cli -p /dev/ttyACM0 info
bq28z-cli -p /dev/ttyACM0 status

# Two-stage custom unlock (user-supplied runtime keys only)
bq28z-cli -p /dev/ttyACM0 unlock --unseal 0x12345678 --full-access 0x9ABCDEF0

# Read/write Data Flash & update typed bq28z610 v0.17 parameters
bq28z-cli -p /dev/ttyACM0 read-df --addr 0x4240 --len 2
bq28z-cli -p /dev/ttyACM0 set-param --name cycle_count --value 0

# Dump & flash arbitrary .srec images
bq28z-cli -p /dev/ttyACM0 dump-srec -o backup.srec
bq28z-cli -p /dev/ttyACM0 flash-srec -i firmware.srec

# Offline multi-gauge SREC analysis & FlashStream conversion
bq28z-cli analyze-srec -i firmware.srec
bq28z-cli srec-to-fs --profile bq28z610_v0_17 -i firmware.srec -o firmware.bq.fs
```

## Battery Flashing Safety Notes

1. **Stable Power Rails**: `libbq28z` checks `power_is_safe()` before every Data Flash write and every ROM erase/program row. Always supply a stable bench power source (3.3 V MCU + valid 2S pack/supply rail) before flashing.
2. **Fail-Safe Two-Phase Commit**: During ROM flashing, IFIB bytes `0x0000..0x0001` (valid firmware signature `0x5AAF`) are held back as `0xFF 0xFF` until all DF/IF/IFIB blocks succeed. If power drops or a transfer aborts, the library refuses to issue `0x08` so the gauge remains safely recoverable in ROM mode (`0x0B`).
3. **No Hardcoded Keys**: Unlock keys are never embedded in firmware or CLI binaries; always supply keys at runtime.

## License

MIT — see [LICENSE](LICENSE).
