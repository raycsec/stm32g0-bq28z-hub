# stm32g0-bq28z-hub

Non-blocking ISO C99 library (`libbq28z`), STM32G0B1 port (`port/stm32g0b1`), and Rust client (`bq28z-core` / `bq28z-cli`) for TI `bq28z610` Firmware `v0.17` (Build 22) over I2C and USB CDC.

[![CI](https://github.com/raycsec/stm32g0-bq28z-hub/actions/workflows/ci.yml/badge.svg)](https://github.com/raycsec/stm32g0-bq28z-hub/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

[English](README.md) | [简体中文](README_CN.md)

## Implemented Features

| Function | Compile Flag | Required Gauge State | Details |
|---|---|---|---|
| Standard telemetry (`0x02..0x3D`), fast/slow tiered polling, hot-plug state machine, USB-PD `BCDB`/`BSDO`/`MIDB` bridge | Always compiled (`BQ28Z_ENABLE_INFO=1`) | `SEALED` | Single-item getters in `include/bq28z/bq28z_api.h` |
| Extended MAC (`DAStatus1/2`, `ITStatus`, Safety/PF, strings) | `BQ28Z_ENABLE_EXT_STATUS` | `SEALED` | Cell 1/2 V/I/T, DOD0, QMax |
| Two-stage unlock (`UNSEAL` + `FULL_ACCESS`), `SEAL`, `RESET`, `PF_CLEAR`, `FET_CONTROL`, `GAUGE_EN` | `BQ28Z_ENABLE_SECURITY` | `SEALED` -> `FULL_ACCESS` | `< 4000 ms` inter-word window, `4500 ms` fail cooldown, `0x0040`/`0x0030` Seal |
| Data Flash read & parameter getters | `BQ28Z_ENABLE_DF_READ` | `SEALED` / `UNSEALED` | 32 B chunked MAC reads (`0x3E`) |
| Data Flash write, parameter setters & key update (`0x0035`) | `BQ28Z_ENABLE_DF_WRITE` | `UNSEALED` / `FULL_ACCESS` | `0x60`/`0x61` checksum + 100 ms commit + read-back verify |
| ROM Mode (`0x0B`) raw flash streaming dump | `BQ28Z_ENABLE_ROM_DUMP` | `FULL_ACCESS` | Callback streaming across DF/IF/IFIB |
| ROM Mode (`0x0B`) erase, row write & `.srec` flash | `BQ28Z_ENABLE_ROM_FLASH` | `FULL_ACCESS` | Two-phase `0x5AAF` IFIB commit + `power_is_safe()` |
| STM32G0B1 Hardware I2C (DMA) / Software Bit-Bang I2C | `BQ28Z_ENABLE_I2C_HW` / `BQ28Z_ENABLE_I2C_SW` | N/A | 100 kHz, Clock Stretching, 9-clock bus recovery |
| USB CDC binary wire protocol, multi-slot hub & HW CRC | `BQ28Z_ENABLE_USB_PROTO` / `BQ28Z_USE_HW_CRC` | N/A | `SOF \| VER \| CMD \| SEQ \| LEN \| PAYLOAD \| CRC16`; up to `BQ28Z_HUB_MAX_SLOTS` concurrent batteries (`0x12 SELECT_SLOT`) |
| Multi-battery I2C multiplexer (`bq28z_i2c_mux.h`) | Always available (header-only) | N/A | Zero-global TCA9548A/PCA9548A 2..8-slot adapter with channel caching |

## Directory Layout

```text
.
├── CMakeLists.txt
├── include/bq28z/          # Public C99 headers (bq28z.h, bq28z_api.h, bq28z_pd_bridge.h, ...)
├── src/                    # C99 library sources + src/internal/ private headers
├── port/stm32g0b1/         # STM32G0B1 DMA I2C, SW bit-bang I2C, HSI48+CRS USB CDC
├── client/crates/
│   ├── bq28z-core/         # Rust library (Transport, SREC, FlashStream, ProfileRegistry, Client)
│   └── bq28z-cli/          # Rust CLI binary
├── examples/               # 5 compilable C99 & Rust examples
├── tests/                  # Mock bq28z610 simulator, C99 unit tests, wire E2E script
└── docs/                   # usb_protocol.md, rom_protocol.md
```

## Compile-Time Configuration & `#error` Rules

Set via `include/bq28z/bq28z_config.h`, CMake `-DBQ28Z_ENABLE_*=ON|OFF`, or compiler `-D` flags:

| Flag | Default | Disabled (`0`/`OFF`) Behavior |
|---|---|---|
| `BQ28Z_ENABLE_EXT_STATUS` | `ON` | Omits `bq28z_info_read_ext_status()` and `bq28z_get_cell_voltages_mv()` |
| `BQ28Z_ENABLE_SECURITY` | `ON` | Excludes `src/bq28z_sec.c` and security union member |
| `BQ28Z_ENABLE_DF_READ` | `ON` | Omits Data Flash read and getter functions |
| `BQ28Z_ENABLE_DF_WRITE` | `ON` | Omits Data Flash write, setter, and key-update functions |
| `BQ28Z_ENABLE_ROM_DUMP` | `ON` | Omits ROM Mode dump functions |
| `BQ28Z_ENABLE_ROM_FLASH` | `ON` | Omits ROM Mode erase/write/commit functions |
| `BQ28Z_ENABLE_USB_PROTO` | `ON` | Excludes `src/bq28z_proto.c` and `usb_cdc_service.c` |
| `BQ28Z_ENABLE_I2C_HW` | `ON` | Excludes `bq28z::i2c_hw` (`port/stm32g0b1/src/i2c_hw_stm32g0.c` and `i2c_msp_stm32g0.c`) |
| `BQ28Z_ENABLE_I2C_SW` | `ON` | Excludes `port/stm32g0b1/src/i2c_sw_bitbang.c` |
| `BQ28Z_USE_HW_CRC` | `OFF` (`1` on `STM32G0B1xx`) | Uses 32 B nibble-table CRC16-CCITT instead of STM32G0B1 `CRC` peripheral |

Compile-time `#error` checks:
- `(BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_SECURITY` fails compilation.
- `(BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_INFO` fails compilation.
- `defined(BQ28Z_PORT_STM32G0B1) && !BQ28Z_ENABLE_I2C_HW && !BQ28Z_ENABLE_I2C_SW` fails compilation.
- `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS && !BQ28Z_PROVIDE_I2C_MSP` fails compilation.

Measured object footprint (`gcc 12.2.0`, `-std=c99 -Os -ffunction-sections -fdata-sections`, pure ELF `.text` sections, `.bss = 0 B` in all profiles):
- Minimal Read-Only (`INFO=1` only): `.text = 5,153 B`, `sizeof(bq28z_ctx_t) = 232 B` (64-bit) / ~148 B (32-bit M0+).
- Telemetry + Unlock + DF R/W (no ROM/USB): `.text = 11,175 B`, `sizeof(bq28z_ctx_t) = 240 B`.
- Full Features + Multi-Slot USB CDC + SW I2C: `.text = 23,758 B`, `sizeof(bq28z_ctx_t) = 248 B`, `sizeof(usb_cdc_service_t) = 1,928 B` (`512 B` RX ring).

## Integration

### CMake (`add_subdirectory`)
```cmake
set(BQ28Z_ENABLE_ROM_DUMP  OFF CACHE BOOL "" FORCE)
set(BQ28Z_ENABLE_ROM_FLASH OFF CACHE BOOL "" FORCE)
add_subdirectory(external/stm32g0-bq28z-hub)
target_link_libraries(app PRIVATE bq28z::core bq28z::i2c_hw) # optional: bq28z::sw_i2c bq28z::proto bq28z::usb_cdc
```

### STM32CubeIDE / Makefile
1. Add include paths: `include`, `src` (internal), and `port/stm32g0b1/include`.
2. Compile base sources: `src/bq28z_profile.c`, `src/bq28z_core.c`, `src/bq28z_interlock.c`, `src/bq28z_info.c`, `src/bq28z_api.c`.
3. Add optional sources matching enabled flags (`src/bq28z_sec.c`, `src/bq28z_df.c`, `src/bq28z_rom.c`, `src/bq28z_proto.c`) and needed STM32 port sources (`port/stm32g0b1/src/{i2c_hw_stm32g0,i2c_msp_stm32g0,i2c_sw_bitbang,usb_cdc_service}.c`; set `BQ28Z_PROVIDE_I2C_MSP=0` and `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS=0` if CubeMX provides its own MSP/IRQ).
4. Pass `-std=c99 -ffunction-sections -fdata-sections` and linker flag `-Wl,--gc-sections`.

### Implementing `bq28z_hal_t` (HW DMA I2C vs SW Bit-Bang I2C)
```c
bq28z_hal_t hal = {0};
#if USE_SW_BITBANG
bq28z_sw_i2c_init(&sw_bus, &gpio_ops, 5u, 500000u);
hal.i2c_write = bq28z_sw_i2c_write;
hal.i2c_read = bq28z_sw_i2c_read;
hal.i2c_write_read = bq28z_sw_i2c_write_read;
hal.i2c_bus_recover = bq28z_sw_i2c_recover;
hal.user_ctx = &sw_bus;
#else
bq28z_hw_i2c_init(&hw_bus);
hal.i2c_write = bq28z_hw_i2c_write;
hal.i2c_read = bq28z_hw_i2c_read;
hal.i2c_write_read = bq28z_hw_i2c_write_read;
hal.i2c_poll = bq28z_hw_i2c_poll;
hal.i2c_bus_recover = bq28z_hw_i2c_recover;
hal.user_ctx = &hw_bus;
#endif
hal.get_tick_ms = my_get_tick_ms;
hal.power_is_safe = my_power_is_safe;
bq28z_init(&gauge, &hal, bq28z_profile_bq28z610_v017());
```

### Rust (`bq28z-core` in `Cargo.toml`)
```toml
[dependencies]
bq28z-core = { path = "../stm32g0-bq28z-hub/client/crates/bq28z-core" }
```

## Usage & Examples

- `examples/c_minimal_readonly/main.c`: `SEALED` telemetry with all optional flags disabled.
- `examples/c_unlock_df_edit/main.c`: Non-blocking two-stage unlock, Data Flash read/write/verify, and `Seal`.
- `examples/c_stm32g0b1_usb_hub/main.c`: STM32G0B1 USB CDC hub binding `libbq28z` + `libbq28z_proto` + handshake arena + `power_is_safe()`.
- `examples/c_stm32g0b1_firmware/` (`main.c`, `usbd_cdc_if_hooks.c/.h`, `README.md` — real STM32CubeMX + ST USB Device CDC middleware template with non-blocking async dispatch, `DMA1_Channel6/7`, HSI16 I2C2 clock, and USB-PD co-operative `wait_yield`): Complete STM32G0B1 firmware reference entry (built with `-DBQ28Z_BUILD_STM32G0_APP=ON`).
- `examples/rust_sdk_usage/src/main.rs`: `bq28z-core` handshake, telemetry, unlock, `dump_srec`, and `flash_srec`.

### Non-Blocking `bq28z_poll()` Loop
```c
bq28z_info_read_std_start(&gauge, &info);
for (;;) {
    usb_cdc_service_poll(&cdc_svc);
    bq28z_status_t st = bq28z_poll(&gauge, HAL_GetTick());
    if (st != BQ28Z_IN_PROGRESS) { break; }
}
```

### Rust CLI Commands (`bq28z-cli`)
```bash
bq28z-cli ports
bq28z-cli -p /dev/ttyACM0 slot                     # query active slot & total slots
bq28z-cli -p /dev/ttyACM0 slot --select 1          # switch hub to battery slot 1
bq28z-cli -p /dev/ttyACM0 --slot 2 info            # target slot 2 for any command
bq28z-cli -p /dev/ttyACM0 info
bq28z-cli -p /dev/ttyACM0 status
bq28z-cli -p /dev/ttyACM0 unlock --unseal 0x12345678 --full-access 0x9ABCDEF0
bq28z-cli -p /dev/ttyACM0 read-df --addr 0x4240 --len 2
bq28z-cli -p /dev/ttyACM0 -y write-df --addr 0x4240 --hex 0000
bq28z-cli -p /dev/ttyACM0 -y set-param --name cycle_count --value 0
bq28z-cli -p /dev/ttyACM0 dump-srec -o backup.srec
bq28z-cli -p /dev/ttyACM0 -y flash-srec -i firmware.srec
bq28z-cli -p /dev/ttyACM0 bus-recover
bq28z-cli analyze-srec -i firmware.srec
bq28z-cli srec-to-fs --profile bq28z610_v0_17 -i firmware.srec -o firmware.bq.fs
```
> Destructive or state-mutating CLI commands (`reset`, `write-df`, `set-param`, `flash-srec`) require explicit `-y` / `--yes` confirmation.

### Multi-Battery Concurrency & RAM Footprint Optimization
- **Core Driver (`bq28z_ctx_t`)**: Zero global mutable state — instantiate `N` independent `bq28z_ctx_t` objects and register them via `usb_cdc_service_add_slot(&cdc_svc, &slot_n, &id)`. `usb_cdc_service_poll()` steps all non-dispatched slots concurrently on every superloop tick while multiplexing host USB commands via `BQ28Z_CMD_SELECT_SLOT` (`0x12`, up to `BQ28Z_HUB_MAX_SLOTS`, default `4`).
- **Physical I2C Topologies** (`bq28z610` has fixed `0x55`/`0x0B` addresses):
  1. **Single I2C2 + TCA9548A/PCA9548A Mux (2..8 batteries)**: Bind `include/bq28z/bq28z_i2c_mux.h` (`bq28z_i2c_mux_t` + `bq28z_i2c_mux_slot_t`) to share one hardware I2C bus with automatic channel caching and error-triggered cache invalidation.
  2. **Dual Hardware I2C (`I2C1` + `I2C2`)**: Set `BQ28Z_PROVIDE_I2C_MSP=0` and `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS=0`, let CubeMX generate `hi2c1`/`hi2c2`, and bind each to its own `bq28z_hw_i2c_stm32g0_t`.
  3. **Hybrid HW I2C + SW Bit-Bang I2C**: Pair `bq28z_hw_i2c_stm32g0_t` with one or more `bq28z_sw_i2c_t` instances.
- **RAM Optimization**: `USB_CDC_RX_RING_SIZE` defaults to `512` bytes (saving 512 B SRAM over 1024 B while still holding a full max-length ROM frame) and `usb_cdc_service_t` fields are ordered by descending alignment to eliminate struct padding.

### Adding a New Chip Profile
- C99: Define `static const bq28z_chip_profile_t my_chip = { ... };`, register into a caller-owned `bq28z_profile_registry_t` via `bq28z_profile_register(&reg, &my_chip)`, and look up with `bq28z_profile_find(&reg, device_type, fw_version)`.
- Rust: Add an entry to `chip_profiles.json` and pass `--profiles-file` / `--profile <id>`.

## STM32G0B1 Wiring & Precautions

| Signal | STM32G0B1 Pin | Hardware Requirement |
|---|---|---|
| `SCL` | `PB10` (`I2C2`) / `PB6` (`I2C1`) | 4.7 kOhm pull-up to 3.3 V; 100 kHz (`I2C_TIMINGR = 0x30420F13` @ 16 MHz HSI16) |
| `SDA` | `PB11` (`I2C2`) / `PB7` (`I2C1`) | 4.7 kOhm pull-up to 3.3 V; `I2C_NOSTRETCH_DISABLE`, HW `TIMEOUTR <= 524.3 ms` (default 170 ms) + `>= 500 ms` SW watchdog |
| `GND` | `VSS` | Common ground with battery `P-` / `PACK-` |
| `PRES` | `PB0` (`OUTPUT_OD`) | 1 kOhm series resistor to pack wake pin (`bq28z610` itself has no PRES pin); release Hi-Z during flash |
| `PWR_GOOD` | `PB1` (Input) | Active-high rail monitor gating DF/ROM writes |
| `USB_DM / DP` | `PA11 / PA12` | `USB_DRD_FS` with crystal-less `HSI48` + `CRS` (USB SOF); verify `STM32G0_REMAP_PA11_PA12` on 32-pin packages |

Precautions:
1. Do not connect programmer or MCU `3.3 V`/`5 V` pins to battery `P+`/`PACK+`. Connect only `GND`, `SDA`, `SCL`, and optional `PRES` (via 1 kOhm).
2. Keep `I2C_NOSTRETCH_DISABLE`, hardware `TIMEOUTR <= 524.3 ms` (default 170 ms), and `>= 500 ms` software watchdog. Call `bq28z_bus_recover()` (9 open-drain SCL pulses + STOP) if SDA locks low.
3. `bq28z_rom_flash_write()` holds back IFIB `0x0000..0x0001` as `0xFF 0xFF` until `bq28z_rom_flash_end()` writes `0x5AAF`. If power drops prior to commit, the gauge stays at ROM address `0x0B` for recovery via `bq28z_rom_recover()` or re-flashing.
4. Pass Unseal and Full Access keys at runtime only; do not commit OEM keys or vendor files.

## Build, Test & License

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
python3 tests/e2e_wire_test.py --sim build/tests/c/bq28z_host_sim

cd client
cargo fmt --check
cargo clippy --workspace --all-targets -- -D warnings
BQ28Z_HOST_SIM_BIN=../build/tests/c/bq28z_host_sim cargo test --workspace
cd ../examples/rust_sdk_usage && cargo check
```

MIT License — see [LICENSE](LICENSE).
