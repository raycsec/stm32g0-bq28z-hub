# stm32g0-bq28z-hub

面向 TI `bq28z610` 固件 `v0.17`（Build 22）的非阻塞 ISO C99 库（`libbq28z`）、STM32G0B1 移植层（`port/stm32g0b1`）与 Rust 上位机库/CLI（`bq28z-core` / `bq28z-cli`），通过 I2C 与 USB CDC 通信。

[![CI](https://github.com/raycsec/stm32g0-bq28z-hub/actions/workflows/ci.yml/badge.svg)](https://github.com/raycsec/stm32g0-bq28z-hub/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

[English](README.md) | [简体中文](README_CN.md)

## 已实现功能

| 功能 | 编译期开关 | 所需芯片状态 | 说明 |
|---|---|---|---|
| 标准遥测（`0x02..0x3D`）、快慢分层轮询、热插拔状态机、USB-PD `BCDB`/`BSDO`/`MIDB` 桥接 | 默认编译（`BQ28Z_ENABLE_INFO=1`） | `SEALED` | `include/bq28z/bq28z_api.h` 提供单项读取接口 |
| 扩展 MAC（`DAStatus1/2`、`ITStatus`、Safety/PF、字符串） | `BQ28Z_ENABLE_EXT_STATUS` | `SEALED` | 电芯 1/2 电压/电流/温度、DOD0、QMax |
| 两阶段解锁（`UNSEAL` + `FULL_ACCESS`）、`SEAL`、`RESET`、`PF_CLEAR`、`FET_CONTROL`、`GAUGE_EN` | `BQ28Z_ENABLE_SECURITY` | `SEALED` -> `FULL_ACCESS` | `< 4000 ms` 字间窗口、`4500 ms` 失败冷却、`0x0040`/`0x0030` 封锁 |
| Data Flash 读取与参数 getter | `BQ28Z_ENABLE_DF_READ` | `SEALED` / `UNSEALED` | 32 B 分块 MAC 读取（`0x3E`） |
| Data Flash 写入、参数 setter 与密钥更新（`0x0035`） | `BQ28Z_ENABLE_DF_WRITE` | `UNSEALED` / `FULL_ACCESS` | `0x60`/`0x61` 校验和 + 100 ms 提交 + 回读校验 |
| ROM 模式（`0x0B`）原始 Flash 流式提取 | `BQ28Z_ENABLE_ROM_DUMP` | `FULL_ACCESS` | DF/IF/IFIB 回调流式读取 |
| ROM 模式（`0x0B`）擦除、行写入与 `.srec` 烧录 | `BQ28Z_ENABLE_ROM_FLASH` | `FULL_ACCESS` | `0x5AAF` IFIB 两阶段提交 + `power_is_safe()` |
| STM32G0B1 硬件 I2C（DMA）/ 软件模拟 I2C | `BQ28Z_ENABLE_I2C_HW` / `BQ28Z_ENABLE_I2C_SW` | N/A | 100 kHz、时钟延展、9 脉冲总线恢复 |
| USB CDC 二进制线协议、多槽枢纽与硬件 CRC | `BQ28Z_ENABLE_USB_PROTO` / `BQ28Z_USE_HW_CRC` | N/A | `SOF \| VER \| CMD \| SEQ \| LEN \| PAYLOAD \| CRC16`；支持 `BQ28Z_HUB_MAX_SLOTS` 路电池并发与 `0x12 SELECT_SLOT` |
| 多电池 I2C 多路复用器（`bq28z_i2c_mux.h`） | 默认可用（纯头文件） | N/A | 零全局状态 TCA9548A/PCA9548A 2..8 路通道缓存适配器 |

## 目录结构

```text
.
├── CMakeLists.txt
├── include/bq28z/          # 公共 C99 头文件（bq28z.h, bq28z_api.h, bq28z_pd_bridge.h 等）
├── src/                    # C99 库源文件与 src/internal/ 内部头文件
├── port/stm32g0b1/         # STM32G0B1 DMA I2C、软件模拟 I2C、HSI48+CRS USB CDC
├── client/crates/
│   ├── bq28z-core/         # Rust 库（Transport, SREC, FlashStream, ProfileRegistry, Client）
│   └── bq28z-cli/          # Rust CLI 工具
├── examples/               # 5 个可编译 C99 与 Rust 示例
├── tests/                  # bq28z610 软件模拟器、C99 单元测试、线协议 E2E 脚本
└── docs/                   # usb_protocol.md, rom_protocol.md
```

## 编译期配置与 `#error` 依赖规则

通过 `include/bq28z/bq28z_config.h`、CMake `-DBQ28Z_ENABLE_*=ON|OFF` 或编译器 `-D` 宏配置：

| 开关 | 默认值 | 关闭（`0`/`OFF`）效果 |
|---|---|---|
| `BQ28Z_ENABLE_EXT_STATUS` | `ON` | 移除 `bq28z_info_read_ext_status()` 与 `bq28z_get_cell_voltages_mv()` |
| `BQ28Z_ENABLE_SECURITY` | `ON` | 不编译 `src/bq28z_sec.c` 并移除安全联合体成员 |
| `BQ28Z_ENABLE_DF_READ` | `ON` | 移除 Data Flash 读取与 getter |
| `BQ28Z_ENABLE_DF_WRITE` | `ON` | 移除 Data Flash 写入、setter 与密钥更新 |
| `BQ28Z_ENABLE_ROM_DUMP` | `ON` | 移除 ROM 模式提取函数 |
| `BQ28Z_ENABLE_ROM_FLASH` | `ON` | 移除 ROM 模式擦除/写入/提交函数 |
| `BQ28Z_ENABLE_USB_PROTO` | `ON` | 不编译 `src/bq28z_proto.c` 与 `usb_cdc_service.c` |
| `BQ28Z_ENABLE_I2C_HW` | `ON` | 不编译 `bq28z::i2c_hw`（`port/stm32g0b1/src/i2c_hw_stm32g0.c` 与 `i2c_msp_stm32g0.c`） |
| `BQ28Z_ENABLE_I2C_SW` | `ON` | 不编译 `port/stm32g0b1/src/i2c_sw_bitbang.c` |
| `BQ28Z_USE_HW_CRC` | `OFF`（`STM32G0B1xx` 为 `1`） | 使用 32 B 半字节查表 CRC16-CCITT 替代 STM32G0B1 硬件 `CRC` 外设 |

编译期 `#error` 规则：
- `(BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_SECURITY` 触发编译错误。
- `(BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_INFO` 触发编译错误。
- `defined(BQ28Z_PORT_STM32G0B1) && !BQ28Z_ENABLE_I2C_HW && !BQ28Z_ENABLE_I2C_SW` 触发编译错误。
- `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS && !BQ28Z_PROVIDE_I2C_MSP` 触发编译错误。

实测目标文件体积（`gcc 12.2.0`，`-std=c99 -Os -ffunction-sections -fdata-sections`，纯 ELF `.text` 节合计，3 档配置 `.bss` 均为 `0 B`）：
- 极简只读（仅 `INFO=1`）：`.text = 5,153 B`，`sizeof(bq28z_ctx_t) = 232 B`（64 位）/ 约 148 B（32 位 M0+）。
- 遥测 + 解锁 + DF 读写（不含 ROM/USB）：`.text = 11,175 B`，`sizeof(bq28z_ctx_t) = 240 B`。
- 全功能 + 多槽 USB CDC + SW I2C：`.text = 23,758 B`，`sizeof(bq28z_ctx_t) = 248 B`，`sizeof(usb_cdc_service_t) = 1,928 B`（`512 B` 接收环形缓冲）。

## 集成步骤

### CMake（`add_subdirectory`）
```cmake
set(BQ28Z_ENABLE_ROM_DUMP  OFF CACHE BOOL "" FORCE)
set(BQ28Z_ENABLE_ROM_FLASH OFF CACHE BOOL "" FORCE)
add_subdirectory(external/stm32g0-bq28z-hub)
target_link_libraries(app PRIVATE bq28z::core bq28z::i2c_hw) # 按需附加 bq28z::sw_i2c bq28z::proto bq28z::usb_cdc
```

### STM32CubeIDE / Makefile
1. 添加头文件目录：`include`、`src`（内部头文件）及 `port/stm32g0b1/include`。
2. 加入基础源文件：`src/bq28z_profile.c`、`src/bq28z_core.c`、`src/bq28z_interlock.c`、`src/bq28z_info.c`、`src/bq28z_api.c`。
3. 按启用开关加入：`src/bq28z_sec.c`、`src/bq28z_df.c`、`src/bq28z_rom.c`、`src/bq28z_proto.c`，以及所需的 STM32 移植源文件 `port/stm32g0b1/src/{i2c_hw_stm32g0,i2c_msp_stm32g0,i2c_sw_bitbang,usb_cdc_service}.c`（若 CubeMX 已生成 MSP/IRQ，定义 `BQ28Z_PROVIDE_I2C_MSP=0` 与 `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS=0` 让出）。
4. 编译选项加 `-std=c99 -ffunction-sections -fdata-sections`，链接选项加 `-Wl,--gc-sections`。

### 实现 `bq28z_hal_t`（切换硬件 DMA I2C 与软件模拟 I2C）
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

### Rust（在 `Cargo.toml` 中引入 `bq28z-core`）
```toml
[dependencies]
bq28z-core = { path = "../stm32g0-bq28z-hub/client/crates/bq28z-core" }
```

## 使用方式与示例

- `examples/c_minimal_readonly/main.c`：关闭全部可选模块的 `SEALED` 遥测示例。
- `examples/c_unlock_df_edit/main.c`：非阻塞两阶段解锁、Data Flash 读写校验与 `Seal`。
- `examples/c_stm32g0b1_usb_hub/main.c`：STM32G0B1 USB CDC 枢纽，绑定 `libbq28z` + `libbq28z_proto` + 握手 Arena + `power_is_safe()`。
- `examples/c_stm32g0b1_firmware/`（`main.c`、`usbd_cdc_if_hooks.c/.h`、`README.md` — 真实 STM32CubeMX + ST USB Device CDC 中间件工程模板，支持非阻塞异步派发、`DMA1_Channel6/7`、HSI16 I2C2 时钟源与 USB-PD 协作式 `wait_yield`）：STM32G0B1 完整固件参考入口（配合 `-DBQ28Z_BUILD_STM32G0_APP=ON` 构建）。
- `examples/rust_sdk_usage/src/main.rs`：调用 `bq28z-core` 执行握手、遥测、解锁、`dump_srec` 与 `flash_srec`。

### 非阻塞 `bq28z_poll()` 调用方式
```c
bq28z_info_read_std_start(&gauge, &info);
for (;;) {
    usb_cdc_service_poll(&cdc_svc);
    bq28z_status_t st = bq28z_poll(&gauge, HAL_GetTick());
    if (st != BQ28Z_IN_PROGRESS) { break; }
}
```

### Rust CLI 命令（`bq28z-cli`）
```bash
bq28z-cli ports
bq28z-cli -p /dev/ttyACM0 slot                     # 查询当前激活槽位与总槽位数
bq28z-cli -p /dev/ttyACM0 slot --select 1          # 切换枢纽到 1 号电池槽位
bq28z-cli -p /dev/ttyACM0 --slot 2 info            # 任意命令指定目标电池槽位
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
> 高危写与复位命令（`reset`、`write-df`、`set-param`、`flash-srec`）必须显式传入 `-y` / `--yes` 确认标志。

### 多电池并发控制与 RAM 占用优化
- **核心驱动层（`bq28z_ctx_t`）**：全库零全局可变状态，可实例化任意 `N` 个独立的 `bq28z_ctx_t`，通过 `usb_cdc_service_add_slot(&cdc_svc, &slot_n, &id)` 注册到单个 USB CDC 枢纽（上限 `BQ28Z_HUB_MAX_SLOTS`，默认 `4`）。`usb_cdc_service_poll()` 每次主循环自动推进所有后台槽位的非阻塞状态机，并通过 `BQ28Z_CMD_SELECT_SLOT`（`0x12`）切换上位机当前操作的电池槽位。
- **物理 I2C 拓扑方案**（`bq28z610` 地址固定为 `0x55` / ROM `0x0B`）：
  1. **单路 I2C2 + TCA9548A/PCA9548A 开关芯片（2..8 颗电池）**：直接使用纯头文件适配器 `include/bq28z/bq28z_i2c_mux.h`（`bq28z_i2c_mux_t` + `bq28z_i2c_mux_slot_t`），自动缓存当前激活通道，遇到总线异常或恢复时自动失效重选。
  2. **双路硬件 I2C（`I2C1` + `I2C2`）**：设置 `BQ28Z_PROVIDE_I2C_MSP=0` 与 `BQ28Z_PROVIDE_I2C_IRQ_HANDLERS=0`，由 CubeMX 分别生成 `hi2c1`/`hi2c2` 并绑定各自独立的 `bq28z_hw_i2c_stm32g0_t`。
  3. **硬件 I2C + 软件模拟 I2C 混搭**：将 `bq28z_hw_i2c_stm32g0_t` 与一个或多个 `bq28z_sw_i2c_t` 组合使用。
- **RAM 占用优化**：`USB_CDC_RX_RING_SIZE` 默认收敛至 `512` 字节（比 1024 B 节省 512 B SRAM，仍完整容纳单帧最大 ROM 报文），并按成员对齐降序重排 `usb_cdc_service_t` 消除结构体填充空洞。

### 添加新芯片配置表
- C99：定义 `static const bq28z_chip_profile_t my_chip = { ... };`，通过调用方持有的 `bq28z_profile_registry_t` 调用 `bq28z_profile_register(&reg, &my_chip)` 并用 `bq28z_profile_find(&reg, device_type, fw_version)` 查找。
- Rust：在 `chip_profiles.json` 中追加芯片节点，命令行传入 `--profiles-file` 与 `--profile <id>`。

## STM32G0B1 接线与安全注意事项

| 信号 | STM32G0B1 引脚 | 硬件要求 |
|---|---|---|
| `SCL` | `PB10`（`I2C2`）/ `PB6`（`I2C1`） | 4.7 kOhm 上拉至 3.3 V；100 kHz（16 MHz HSI16 下 `I2C_TIMINGR = 0x30420F13`） |
| `SDA` | `PB11`（`I2C2`）/ `PB7`（`I2C1`） | 4.7 kOhm 上拉至 3.3 V；`I2C_NOSTRETCH_DISABLE`，硬件 `TIMEOUTR <= 524.3 ms`（默认 170 ms）+ 软件 `>= 500 ms` 看门狗 |
| `GND` | `VSS` | 与电池 `P-` / `PACK-` 共地 |
| `PRES` | `PB0`（开漏输出） | 串 1 kOhm 电阻接电池包唤醒脚（`bq28z610` 芯片本身无 PRES 脚）；刷写期间释放高阻 |
| `PWR_GOOD` | `PB1`（输入） | 电源监控高电平有效输入，门控 DF/ROM 写入 |
| `USB_DM / DP` | `PA11 / PA12` | `USB_DRD_FS`，无晶振 `HSI48` + `CRS`（USB SOF）；32 脚封装核对 `STM32G0_REMAP_PA11_PA12` |

注意事项：
1. 严禁将烧录器或 MCU 的 `3.3 V`/`5 V` 电源脚接入电池 `P+`/`PACK+`。仅连接 `GND`、`SDA`、`SCL` 及可选 `PRES`（串 1 kOhm）。
2. 硬件 I2C 保持 `I2C_NOSTRETCH_DISABLE`，硬件 `TIMEOUTR <= 524.3 ms`（默认 170 ms）+ 软件 `>= 500 ms` 看门狗兜底。SDA 拉死时调用 `bq28z_bus_recover()` 输出 9 个开漏 SCL 脉冲及 STOP。
3. `bq28z_rom_flash_write()` 将 IFIB `0x0000..0x0001` 暂存为 `0xFF 0xFF`，仅在 `bq28z_rom_flash_end()` 写入 `0x5AAF`。若此前掉电，芯片停留在 ROM 地址 `0x0B`，可通过 `bq28z_rom_recover()` 或重刷恢复。
4. Unseal 与 Full Access 密钥仅在运行时传入，不要将原厂密钥或厂商专有文件提交到仓库。

## 构建、测试与许可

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

基于 [MIT License](LICENSE) 开源。
