#ifndef STM32G0_BOARD_CFG_H
#define STM32G0_BOARD_CFG_H

#include <stdint.h>

/* RM0444 Table 174: fI2CCLK = 48 MHz -> 100 kHz Standard Mode
 * PRESC=0xB, SCLDEL=0x4, SDADEL=0x2, SCLH=0x0F, SCLL=0x13 */
#define STM32G0_I2C_TIMING_48MHZ_100KHZ  0xB0420F13u

/* RM0444 Sec 32.9.6: I2C_TIMEOUTR >= 500 ms */
#define STM32G0_I2C_TIMEOUT_MS           500u

/* Default I2C backend selection: 0 = HW I2C1, 1 = SW Bit-Bang I2C */
#ifndef BQ28Z_USE_SW_I2C
#define BQ28Z_USE_SW_I2C                 0
#endif

/* STM32G0B1 32-pin packages share PA11/PA12 with PA9/PA10 via SYSCFG_CFGR1 */
#ifndef STM32G0_REMAP_PA11_PA12
#define STM32G0_REMAP_PA11_PA12          0
#endif

/* Power-rail safety thresholds (mV) gating DF/ROM erase & program */
#define STM32G0_VDD_MIN_MV               3000u
#define STM32G0_VDD_MAX_MV               3600u
#define STM32G0_VBAT_MIN_MV              5400u

/* Static USB CDC ring buffer capacities (power of 2) */
#define USB_CDC_RX_RING_SIZE             1024u
#define USB_CDC_TX_RING_SIZE             1024u

#endif
