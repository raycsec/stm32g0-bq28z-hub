# STM32G0B1 CubeMX Firmware Integration Template

This directory is a real hardware integration template for **STM32G0B1** using **STM32CubeG0 HAL** and **ST USB Device CDC Middleware** (`USB_DEVICE/App/usbd_cdc_if.c`), designed to co-exist in a single bare-metal superloop with latency-sensitive stacks such as **USB-PD 3.x (UCPD `GoodCRC`/`PS_RDY`)**.

## Default Hardware Pinout & DMA Allocation

All defaults in `port/stm32g0b1/include/stm32g0_board_cfg.h` can be overridden via `-D...` compile definitions:

| Resource | Default | Notes |
| --- | --- | --- |
| I2C Peripheral | `I2C2` (`PB10` SCL / `PB11` SDA, `AF6`) | 100 kHz standard-mode, 16 MHz HSI16 kernel clock (`0x30420F13u`, decoupled from SYSCLK) |
| I2C2 DMA TX / RX | `DMA1_Channel6` / `DMA1_Channel7` | Leaves `DMA1_Channel1..5` free for UCPD / USB-PD |
| Shared NVIC IRQs | `I2C2_3_IRQn`, `DMA1_Ch4_7_DMA2_Ch1_5_DMAMUX1_OVR_IRQn` | `HAL_I2C_MspDeInit` never disables shared NVIC lines |
| USB Device | `USB_DRD_FS` (`PA11`/`PA12`) | Crystal-less HSI48 + USB SOF CRS + `HAL_PWREx_EnableVddUSB()` |
| Safety GPIOs | `PB0` (`PRES` OD) / `PB1` (`PWR_GOOD` IN) | Pre-latched `ODR=1` before `OUTPUT_OD` init |

## Non-Blocking Bare-Metal Superloop & USB-PD Co-existence

1. **Zero-Stall USB Protocol Dispatch**: `usb_cdc_service_poll()` drives `bq28z_proto_dispatch_start()` / `bq28z_proto_dispatch_poll()`, stepping every long-running operation (`UNLOCK`, `DF_READ`/`WRITE`, `ROM_FLASH_BEGIN` 1000 ms enter + 3x250 ms page erase + 400 ms DF erase + 250 ms IF erase, `ROM_FLASH_END`, `ROM_DUMP`) one non-blocking tick per loop iteration.
2. **Co-operative I2C DMA Yield**: `main.c` registers `app_pd_service_poll()` via `bq28z_hw_i2c_set_yield()` and `hal.yield`, replacing blocking `__WFI()` during short I2C DMA transactions so your USB-PD stack continues servicing `GoodCRC` / `PS_RDY` with sub-millisecond latency.
3. **ST USB Device Middleware Wiring**:
   - **With CubeMX-generated `usbd_cdc_if.c`**: Keep `-DBQ28Z_PROVIDE_USBD_CDC_HOOKS=OFF` (default) and call `app_usb_cdc_rx_callback(Buf, *Len)` in `CDC_Receive_FS()`, `app_usb_cdc_tx_cplt_callback()` in `CDC_TransmitCplt_FS()`, and `app_usb_cdc_reset_callback()` in `CDC_DeInit_FS()`.
   - **Using the bundled template**: Pass `-DBQ28Z_BUILD_STM32G0_APP=ON -DBQ28Z_PROVIDE_USBD_CDC_HOOKS=ON` to compile `usbd_cdc_if_hooks.c` providing `USBD_Interface_fops_FS` and `CDC_Transmit_FS` directly.
