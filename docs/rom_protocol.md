# TI bq28z610 (v0.17) ROM Mode & Data Flash Protocol Reference

## 1. Bus Addressing

- **Normal Mode**: 7-bit `0x55` (`0xAA` write / `0xAB` read), 100 kHz Standard Mode.
- **ROM Mode**: 7-bit `0x0B` (`0x16` write / `0x17` read), `SMB_I2C` framing, 100 kHz Standard Mode.

## 2. Flash Geometry (`bq28z610` / `bq9002`)

| Region | Logical SREC Range | Capacity | ROM Base Offset | Row Write Unit |
|---|---|---|---|---|
| Data Flash (DF) | `0x004000..0x005FFF` | 8,192 B | `0x4000` | 32 B (`0x0F`, 3 ms) |
| Instruction Flash (IF) | `0x100000..0x10DFFF` | 57,344 B | `0x0000` | 32 B (`0x05`, 2 ms) |
| IF Info Block (IFIB) | `0x140000..0x1401FF` | 512 B | `0x0000` (bank `0x00B8`) | 32 B (`0x05`, 100 ms) |

## 3. ROM Mode (`0x0B`) Opcodes

| Opcode | Operation | Wire Format | Delay |
|---|---|---|---|
| `0x00` | Set row offset | `<off_lo> <off_hi>` | — |
| `0x02` | Read IF/IFIB 32 B row | SMBus Block Read `[cnt, data[32]]` | — |
| `0x05` | Write IF/IFIB block | `<len=N+2> <off_lo> <off_hi> <data[N]>` | 2 ms / 100 ms |
| `0x06` | Erase page/row | `<row_lo> <row_hi>` (after `0x1A DE 83`) | 250 ms |
| `0x07` | Mass erase IF | `0xDE 0x83` | 250 ms |
| `0x08` | Exit ROM / execute FW | `0x11` | 1000 ms |
| `0x09`/`0x0A` | Control reg addr / data | `0x0000=0x00CC`, `0x0002=0x0000` (IF) or `0x00B8` (IFIB) | — |
| `0x0D` | Read ROM version | 2 B LE | — |
| `0x0E` | Read DF 32 B row | SMBus Block Read `[cnt, data[32]]` | — |
| `0x0F` | Write DF block | `<len=N+2> <addr_lo> <addr_hi> <data[N]>` | 3 ms |
| `0x11` | Mass erase DF | `0xDE 0x83` | 400 ms |
| `0x12`/`0x13`/`0x14` | Read IF / Row / DF 16-bit checksum | 2 B read | 50 ms |
| `0x1A` | Flash unlock key | `0xDE 0x83` (`0x83DE` LE) | — |

## 4. Fail-Safe Two-Phase Commit (`0x5AAF`)

During programming, IFIB offset `0x0000..0x0001` is written as `0xFF 0xFF` first. Only after every DF, IF, and IFIB block succeeds and `power_is_safe()` holds does `bq28z_rom_flash_end()` write `0x05 0x04 0x00 0x00 0xAF 0x5A` followed by `0x08 0x11`. Any abort leaves the gauge safely in ROM mode (`0x0B`).
