# stm32g0-bq28z-hub

[English](README.md) | [简体中文](README_CN.md)

[![CI](https://github.com/example/stm32g0-bq28z-hub/actions/workflows/ci.yml/badge.svg)](https://github.com/example/stm32g0-bq28z-hub/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C99](https://img.shields.io/badge/Embedded-ISO%20C99-00599C.svg)](firmware/libbq28z)
[![Rust](https://img.shields.io/badge/Host-Rust%202021-DEA584.svg)](client)

面向德州仪器（TI）电量计的生产级、洁净室开源双端库（嵌入式 **ISO C99** + 上位机 **Rust**）与 **STM32G0B1** USB CDC 枢纽固件：对 **`bq28z610` 固件 `v0.17`（Build 22）** 提供最完整、逐字节验证的一等支持，同时采用 Profile 驱动的多芯片可扩展架构，支持通用电量计通信、SREC 固件分析与 FlashStream 转换。

## 架构概览

- **杜绝原始 I2C 透传**：所有 SMBus/I2C 事务、MAC 校验和（`0x3E`/`0x60`/`0x61`）、两阶段解锁时间窗口（`< 4 s`）及 ROM 模式刷写状态机均在 STM32G0B1 的 `libbq28z` 内原生执行。
- **Rust 核心动态 SREC / FlashStream 处理**：`bq28z-core` 负责通用 Motorola S-record（`S0/S1/S2/S3/S7/S8/S9`）解析、编码、内存区段分析、FlashStream（`.bq.fs`/`.df.fs`）解析/生成与按 Profile 分块；MCU 仅处理语义命令与原始二进制块流。
- **Cortex-M0+ 超低开销 C99**：全嵌入式代码零 `malloc`/`free`、热路径纯定点整数运算（mV、mA、0.1 K、mAh、cWh）、零拷贝回调流式读写、静态环形缓冲与确定性有限状态机。
- **可扩展多芯片配置表**：寄存器映射、Data Flash 偏移与 ROM 几何布局统一抽象至 `bq28z_chip_profile_t`（C）与 `chip_profiles.json`（Rust），扩展 `bq28z620` 等其他 TI 电量计无需改动核心状态机。

## 仓库目录结构

```text
.
├── CMakeLists.txt
├── firmware/
│   ├── libbq28z/          # 硬件无关 ISO C99 核心库（bq28z::core）
│   ├── libbq28z_proto/    # 紧凑 CRC16-CCITT 二进制线协议（bq28z::proto）
│   └── port_stm32g0b1/    # STM32G0B1 硬件 I2C + 软件模拟 I2C + 无晶振 USB CDC
├── client/
│   ├── Cargo.toml
│   └── crates/
│       ├── bq28z-core/    # 可复用 Rust 库（Transport、SREC、FlashStream、Profile、Client）
│       └── bq28z-cli/     # 基于 bq28z-core 的命令行工具
├── tests/
│   ├── c/                 # 高保真 bq28z610 v0.17 模拟器、C99 单元测试与 bq28z_host_sim
│   └── e2e_wire_test.py   # 二进制线协议端到端自动化验证脚本
└── docs/
    ├── usb_protocol.md
    └── rom_protocol.md
```

## STM32G0B1 硬件接线与外设配置

| 信号 | STM32G0B1 默认引脚 | 说明 |
|---|---|---|
| `I2C1_SCL` | `PB6`（开漏 + 上拉） | 100 kHz 标准模式（48 MHz 下 `I2C_TIMINGR = 0xB0420F13`），`I2C_NOSTRETCH_DISABLE`，超时 >= 500 ms |
| `I2C1_SDA` | `PB7`（开漏 + 上拉） | 支持通过 `-DBQ28Z_USE_SW_I2C=1` 切换至支持时钟延展与 9 脉冲恢复的软件模拟 I2C |
| `USB_DM / DP` | `PA11 / PA12` | 内置 `USB_DRD_FS` PHY，无晶振 `HSI48 + CRS`（USB SOF 同步）；32 脚封装按引脚图配置 `STM32G0_REMAP_PA11_PA12` |
| `PRES` | `PB0`（开漏输出） | 主机侧开漏电池包唤醒控制（`bq28z610` 芯片本身无 PRES 引脚；刷写期间保持高阻释放） |
| `PWR_GOOD` | `PB1`（输入） | 电源轨健康监测，门控所有 Data Flash 与 ROM 擦写操作 |

## 快速开始

### 1. 构建并运行 C99 库与模拟测试

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### 2. 构建并测试 Rust 工作区（含 C↔Rust 端到端联调）

```bash
cd client
cargo fmt --check
cargo clippy --workspace --all-targets -- -D warnings
BQ28Z_HOST_SIM_BIN=../build/tests/c/bq28z_host_sim cargo test --workspace
```

### 3. CLI 使用示例

```bash
# 列出可用串口
bq28z-cli ports

# 未鉴权（SEALED）全量标准寄存器与公开 MAC 遥测读取
bq28z-cli -p /dev/ttyACM0 info
bq28z-cli -p /dev/ttyACM0 status

# 两阶段自定义密钥解锁（仅运行时传入，严禁硬编码）
bq28z-cli -p /dev/ttyACM0 unlock --unseal 0x12345678 --full-access 0x9ABCDEF0

# Data Flash 读写与 bq28z610 v0.17 强类型参数修改
bq28z-cli -p /dev/ttyACM0 read-df --addr 0x4240 --len 2
bq28z-cli -p /dev/ttyACM0 set-param --name cycle_count --value 0

# 导出与刷写任意 .srec 固件镜像
bq28z-cli -p /dev/ttyACM0 dump-srec -o backup.srec
bq28z-cli -p /dev/ttyACM0 flash-srec -i firmware.srec

# 离线多型号 SREC 固件分析与 FlashStream 转换
bq28z-cli analyze-srec -i firmware.srec
bq28z-cli srec-to-fs --profile bq28z610_v0_17 -i firmware.srec -o firmware.bq.fs
```

## 电池刷写安全注意事项

1. **稳定供电互锁**：`libbq28z` 在每次 Data Flash 写入及 ROM 擦除/行编程前均强制检查 `power_is_safe()`。刷写前请确保 MCU 3.3 V 与电池包供电稳定。
2. **两阶段防变砖提交**：ROM 刷写期间，IFIB 偏移 `0x0000..0x0001` 的有效固件标志 `0x5AAF` 会被暂存为 `0xFF 0xFF`，仅在所有 DF/IF/IFIB 块全部写入完成后于 `bq28z_rom_flash_end()` 最终提交；若中途断电或异常中止，库将拒绝发送 `0x08` 退出命令，使芯片安全停留在 ROM 模式（`0x0B`）等待重刷。
3. **零硬编码密钥**：固件与上位机不包含任何第三方解锁密钥，所有密钥均在运行时由调用方显式传入。

## 开源协议

MIT — 详见 [LICENSE](LICENSE)。
