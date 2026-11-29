#ifndef STM32G0_BOARD_CFG_H
#define STM32G0_BOARD_CFG_H

#include <stdint.h>

/* I2C peripheral kernel clock (Hz) and RM0444 Table 226 timing for 100 kHz Standard Mode:
 * PRESC=0x3, SCLDEL=0x4, SDADEL=0x2, SCLH=0x0F, SCLL=0x13 @ 16 MHz HSI16 */
#ifndef STM32G0_I2C_CLK_HZ
#define STM32G0_I2C_CLK_HZ               16000000u /* HSI16 kernel clock */
#endif
#ifndef STM32G0_I2C_TIMING_100KHZ
#define STM32G0_I2C_TIMING_100KHZ        0x30420F13u
#endif

/* Hardware I2C_TIMEOUTR caps at 524.28 ms @ 16 MHz HSI16 (TIMEOUTA=0xFFF);
 * software HAL_GetTick() watchdog enforces >= 500 ms total transaction timeout. */
#ifndef STM32G0_I2C_HW_TIMEOUT_MS
#define STM32G0_I2C_HW_TIMEOUT_MS        170u
#endif
#ifndef STM32G0_I2C_TIMEOUT_MS
#define STM32G0_I2C_TIMEOUT_MS           500u
#endif

/* Default I2C backend selection: 0 = HW I2C, 1 = SW Bit-Bang I2C */
#ifndef BQ28Z_USE_SW_I2C
#define BQ28Z_USE_SW_I2C                 0
#endif

/* Set to 0 in STM32CubeMX projects that generate their own HAL_I2C_MspInit/IRQ */
#ifndef BQ28Z_PROVIDE_I2C_MSP
#define BQ28Z_PROVIDE_I2C_MSP            1
#endif
#ifndef BQ28Z_PROVIDE_I2C_IRQ_HANDLERS
#define BQ28Z_PROVIDE_I2C_IRQ_HANDLERS   1
#endif

#if BQ28Z_PROVIDE_I2C_IRQ_HANDLERS && !BQ28Z_PROVIDE_I2C_MSP
#error "BQ28Z_PROVIDE_I2C_IRQ_HANDLERS=1 requires BQ28Z_PROVIDE_I2C_MSP=1"
#endif

/* Overridable STM32G0B1 I2C2 + DMA1 board mapping (used when STM32G0B1xx is defined) */
#ifndef STM32G0_I2C_INSTANCE
#define STM32G0_I2C_INSTANCE             I2C2
#endif
#ifndef STM32G0_I2C_SCL_PORT
#define STM32G0_I2C_SCL_PORT             GPIOB
#endif
#ifndef STM32G0_I2C_SCL_PIN
#define STM32G0_I2C_SCL_PIN              GPIO_PIN_10
#endif
#ifndef STM32G0_I2C_SDA_PORT
#define STM32G0_I2C_SDA_PORT             GPIOB
#endif
#ifndef STM32G0_I2C_SDA_PIN
#define STM32G0_I2C_SDA_PIN              GPIO_PIN_11
#endif
#ifndef STM32G0_I2C_GPIO_AF
#define STM32G0_I2C_GPIO_AF              GPIO_AF6_I2C2
#endif
/* Default I2C2 DMA to DMA1_Channel6/7 so DMA1_Ch1..5 remain free for USB-PD (UCPD) */
#ifndef STM32G0_I2C_TX_DMA_CH
#define STM32G0_I2C_TX_DMA_CH            DMA1_Channel6
#endif
#ifndef STM32G0_I2C_RX_DMA_CH
#define STM32G0_I2C_RX_DMA_CH            DMA1_Channel7
#endif
#ifndef STM32G0_I2C_TX_DMA_REQ
#define STM32G0_I2C_TX_DMA_REQ           DMA_REQUEST_I2C2_TX
#endif
#ifndef STM32G0_I2C_RX_DMA_REQ
#define STM32G0_I2C_RX_DMA_REQ           DMA_REQUEST_I2C2_RX
#endif
#ifndef STM32G0_I2C_IRQn
#define STM32G0_I2C_IRQn                 I2C2_3_IRQn
#endif
#ifndef STM32G0_I2C_DMA_IRQn
#define STM32G0_I2C_DMA_IRQn             DMA1_Ch4_7_DMA2_Ch1_5_DMAMUX1_OVR_IRQn
#endif
#ifndef STM32G0_I2C_IRQ_HANDLER
#define STM32G0_I2C_IRQ_HANDLER          I2C2_3_IRQHandler
#endif
#ifndef STM32G0_I2C_DMA_IRQ_HANDLER
#define STM32G0_I2C_DMA_IRQ_HANDLER      DMA1_Ch4_7_DMA2_Ch1_5_DMAMUX1_OVR_IRQHandler
#endif
/* Default I2C2 kernel clock source: HSI16 (16 MHz), decoupled from SYSCLK/PCLK1 */
#ifndef STM32G0_I2C_PERIPH_CLK_SEL
#define STM32G0_I2C_PERIPH_CLK_SEL       RCC_PERIPHCLK_I2C2
#endif
#ifndef STM32G0_I2C_CLK_SOURCE
#define STM32G0_I2C_CLK_SOURCE           RCC_I2C2CLKSOURCE_HSI
#endif
#ifndef STM32G0_I2C_CLK_SOURCE_FIELD
#define STM32G0_I2C_CLK_SOURCE_FIELD     I2c2ClockSelection
#endif
#ifndef STM32G0_I2C_CLK_ENABLE
#define STM32G0_I2C_CLK_ENABLE()         __HAL_RCC_I2C2_CLK_ENABLE()
#endif
#ifndef STM32G0_I2C_CLK_DISABLE
#define STM32G0_I2C_CLK_DISABLE()        __HAL_RCC_I2C2_CLK_DISABLE()
#endif
#ifndef STM32G0_I2C_GPIO_CLK_ENABLE
#define STM32G0_I2C_GPIO_CLK_ENABLE()    __HAL_RCC_GPIOB_CLK_ENABLE()
#endif
#ifndef STM32G0_I2C_DMA_CLK_ENABLE
#define STM32G0_I2C_DMA_CLK_ENABLE()     __HAL_RCC_DMA1_CLK_ENABLE()
#endif

/* STM32G0B1 32-pin packages share PA11/PA12 with PA9/PA10 via SYSCFG_CFGR1 */
#ifndef STM32G0_REMAP_PA11_PA12
#define STM32G0_REMAP_PA11_PA12          0
#endif

/* Power-rail safety thresholds (mV) gating DF/ROM erase & program */
#define STM32G0_VDD_MIN_MV               3000u
#define STM32G0_VDD_MAX_MV               3600u
#define STM32G0_VBAT_MIN_MV              5400u

/* Static USB CDC ring buffer capacity (power of 2, >= 512 recommended; 512 B saves 512 B RAM) */
#ifndef USB_CDC_RX_RING_SIZE
#define USB_CDC_RX_RING_SIZE             512u
#endif

/* Maximum concurrent battery slots multiplexed over one USB CDC hub service */
#ifndef BQ28Z_HUB_MAX_SLOTS
#define BQ28Z_HUB_MAX_SLOTS              4u
#endif

#endif
