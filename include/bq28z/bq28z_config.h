#ifndef BQ28Z_CONFIG_H
#define BQ28Z_CONFIG_H

/* Base SEALED telemetry is always compiled; optional modules are off-switchable */
#ifndef BQ28Z_ENABLE_INFO
#define BQ28Z_ENABLE_INFO           1
#endif

#ifndef BQ28Z_ENABLE_EXT_STATUS
#define BQ28Z_ENABLE_EXT_STATUS     1
#endif

#ifndef BQ28Z_ENABLE_SECURITY
#define BQ28Z_ENABLE_SECURITY       1
#endif

#ifndef BQ28Z_ENABLE_DF_READ
#define BQ28Z_ENABLE_DF_READ        1
#endif

#ifndef BQ28Z_ENABLE_DF_WRITE
#define BQ28Z_ENABLE_DF_WRITE       1
#endif

#ifndef BQ28Z_ENABLE_ROM_DUMP
#define BQ28Z_ENABLE_ROM_DUMP       1
#endif

#ifndef BQ28Z_ENABLE_ROM_FLASH
#define BQ28Z_ENABLE_ROM_FLASH      1
#endif

#ifndef BQ28Z_ENABLE_USB_PROTO
#define BQ28Z_ENABLE_USB_PROTO      1
#endif

#ifndef BQ28Z_ENABLE_I2C_HW
#define BQ28Z_ENABLE_I2C_HW         1
#endif

#ifndef BQ28Z_ENABLE_I2C_SW
#define BQ28Z_ENABLE_I2C_SW         1
#endif

#ifndef BQ28Z_USE_HW_CRC
#ifdef STM32G0B1xx
#define BQ28Z_USE_HW_CRC            1
#else
#define BQ28Z_USE_HW_CRC            0
#endif
#endif

/* Compile-time dependency interlocks */
#if (BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_SECURITY
#error "BQ28Z_ENABLE_DF_WRITE, BQ28Z_ENABLE_ROM_DUMP, and BQ28Z_ENABLE_ROM_FLASH require BQ28Z_ENABLE_SECURITY=1"
#endif

#if (BQ28Z_ENABLE_DF_WRITE || BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH) && !BQ28Z_ENABLE_INFO
#error "BQ28Z_ENABLE_DF_WRITE, BQ28Z_ENABLE_ROM_DUMP, and BQ28Z_ENABLE_ROM_FLASH require BQ28Z_ENABLE_INFO=1 for safety interlocks"
#endif

#if defined(BQ28Z_PORT_STM32G0B1) && !BQ28Z_ENABLE_I2C_HW && !BQ28Z_ENABLE_I2C_SW
#error "port_stm32g0b1 requires at least one of BQ28Z_ENABLE_I2C_HW=1 or BQ28Z_ENABLE_I2C_SW=1"
#endif

/* Portable ISO C99 compile-time assertion */
#define BQ28Z_SA_JOIN2(a, b) a##b
#define BQ28Z_SA_JOIN(a, b)  BQ28Z_SA_JOIN2(a, b)
#define BQ28Z_STATIC_ASSERT(cond, name) \
    typedef char BQ28Z_SA_JOIN(bq28z_static_assert_, name)[(cond) ? 1 : -1]

/* Shared scratchpad size (36 B MAC block / 36 B ROM block, 4-byte aligned) */
#define BQ28Z_SCRATCH_SIZE          40u

/* Half-duplex wire payload scales with enabled features */
#ifndef BQ28Z_PROTO_MAX_PAYLOAD
#if BQ28Z_ENABLE_ROM_DUMP || BQ28Z_ENABLE_ROM_FLASH
#define BQ28Z_PROTO_MAX_PAYLOAD     320u
#elif BQ28Z_ENABLE_EXT_STATUS || BQ28Z_ENABLE_DF_READ || BQ28Z_ENABLE_DF_WRITE
#define BQ28Z_PROTO_MAX_PAYLOAD     160u
#else
#define BQ28Z_PROTO_MAX_PAYLOAD     64u
#endif
#endif

/* Runtime interlock thresholds (fixed-point integer units) */
#ifndef BQ28Z_INTERLOCK_TEMP_MIN_01K
#define BQ28Z_INTERLOCK_TEMP_MIN_01K    2731u /* 0.0 C */
#endif
#ifndef BQ28Z_INTERLOCK_TEMP_MAX_01K
#define BQ28Z_INTERLOCK_TEMP_MAX_01K    3181u /* 45.0 C */
#endif
#ifndef BQ28Z_INTERLOCK_MAX_ABS_CURR_MA
#define BQ28Z_INTERLOCK_MAX_ABS_CURR_MA 500u
#endif

/* Capability bitmask reported by PING/HANDSHAKE */
#define BQ28Z_CAP_INFO          (1u << 0u)
#define BQ28Z_CAP_EXT_STATUS    (1u << 1u)
#define BQ28Z_CAP_SECURITY      (1u << 2u)
#define BQ28Z_CAP_DF_READ       (1u << 3u)
#define BQ28Z_CAP_DF_WRITE      (1u << 4u)
#define BQ28Z_CAP_ROM_DUMP      (1u << 5u)
#define BQ28Z_CAP_ROM_FLASH     (1u << 6u)
#define BQ28Z_CAP_NONBLOCKING   (1u << 7u)

#define BQ28Z_COMPILED_CAPS_MASK ( \
    (BQ28Z_ENABLE_INFO       ? BQ28Z_CAP_INFO       : 0u) | \
    (BQ28Z_ENABLE_EXT_STATUS ? BQ28Z_CAP_EXT_STATUS : 0u) | \
    (BQ28Z_ENABLE_SECURITY   ? BQ28Z_CAP_SECURITY   : 0u) | \
    (BQ28Z_ENABLE_DF_READ    ? BQ28Z_CAP_DF_READ    : 0u) | \
    (BQ28Z_ENABLE_DF_WRITE   ? BQ28Z_CAP_DF_WRITE   : 0u) | \
    (BQ28Z_ENABLE_ROM_DUMP   ? BQ28Z_CAP_ROM_DUMP   : 0u) | \
    (BQ28Z_ENABLE_ROM_FLASH  ? BQ28Z_CAP_ROM_FLASH  : 0u) | \
    BQ28Z_CAP_NONBLOCKING )

#endif
