cmake_minimum_required(VERSION 3.16)
project(stm32g0_bq28z_hub C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(BQ28Z_ENABLE_EXT_STATUS "Compile extended MAC telemetry" ON)
option(BQ28Z_ENABLE_SECURITY   "Compile two-stage unlock, seal, reset, and control cmds" ON)
option(BQ28Z_ENABLE_DF_READ    "Compile Data Flash read and parameter getters" ON)
option(BQ28Z_ENABLE_DF_WRITE   "Compile Data Flash write, parameter setters, and key update" ON)
option(BQ28Z_ENABLE_ROM_DUMP   "Compile ROM mode raw flash dump" ON)
option(BQ28Z_ENABLE_ROM_FLASH  "Compile ROM mode erase & flash programmer" ON)
option(BQ28Z_ENABLE_USB_PROTO  "Build binary wire protocol and USB CDC service" ON)
option(BQ28Z_ENABLE_I2C_HW     "Enable STM32G0B1 hardware I2C DMA backend" ON)
option(BQ28Z_ENABLE_I2C_SW     "Enable software bit-bang I2C backend" ON)
option(BQ28Z_USE_HW_CRC        "Use STM32G0B1 hardware CRC peripheral" OFF)
option(BQ28Z_BUILD_TESTS       "Build C99 mock simulator and unit tests" ON)
option(BQ28Z_BUILD_EXAMPLES    "Build C99 compilable examples" ON)

set(BQ28Z_CORE_SOURCES
    src/bq28z_profile.c
    src/bq28z_core.c
    src/bq28z_interlock.c
    src/bq28z_info.c
    src/bq28z_api.c
)
if(BQ28Z_ENABLE_SECURITY)
    list(APPEND BQ28Z_CORE_SOURCES src/bq28z_sec.c)
endif()
if(BQ28Z_ENABLE_DF_READ OR BQ28Z_ENABLE_DF_WRITE)
    list(APPEND BQ28Z_CORE_SOURCES src/bq28z_df.c)
endif()
if(BQ28Z_ENABLE_ROM_DUMP OR BQ28Z_ENABLE_ROM_FLASH)
    list(APPEND BQ28Z_CORE_SOURCES src/bq28z_rom.c)
endif()

add_library(bq28z_core STATIC ${BQ28Z_CORE_SOURCES})
add_library(bq28z::core ALIAS bq28z_core)
target_include_directories(bq28z_core
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_definitions(bq28z_core PUBLIC
    BQ28Z_ENABLE_INFO=1
    BQ28Z_ENABLE_EXT_STATUS=$<BOOL:${BQ28Z_ENABLE_EXT_STATUS}>
    BQ28Z_ENABLE_SECURITY=$<BOOL:${BQ28Z_ENABLE_SECURITY}>
    BQ28Z_ENABLE_DF_READ=$<BOOL:${BQ28Z_ENABLE_DF_READ}>
    BQ28Z_ENABLE_DF_WRITE=$<BOOL:${BQ28Z_ENABLE_DF_WRITE}>
    BQ28Z_ENABLE_ROM_DUMP=$<BOOL:${BQ28Z_ENABLE_ROM_DUMP}>
    BQ28Z_ENABLE_ROM_FLASH=$<BOOL:${BQ28Z_ENABLE_ROM_FLASH}>
    BQ28Z_ENABLE_USB_PROTO=$<BOOL:${BQ28Z_ENABLE_USB_PROTO}>
    BQ28Z_ENABLE_I2C_HW=$<BOOL:${BQ28Z_ENABLE_I2C_HW}>
    BQ28Z_ENABLE_I2C_SW=$<BOOL:${BQ28Z_ENABLE_I2C_SW}>
    BQ28Z_USE_HW_CRC=$<BOOL:${BQ28Z_USE_HW_CRC}>
)
target_compile_features(bq28z_core PUBLIC c_std_99)

if(BQ28Z_ENABLE_USB_PROTO)
    add_library(bq28z_proto STATIC src/bq28z_proto.c)
    add_library(bq28z::proto ALIAS bq28z_proto)
    target_link_libraries(bq28z_proto PUBLIC bq28z::core)
    target_compile_features(bq28z_proto PUBLIC c_std_99)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bq28z_core PRIVATE -Wall -Wextra -Wpedantic -Werror -ffunction-sections -fdata-sections)
    if(TARGET bq28z_proto)
        target_compile_options(bq28z_proto PRIVATE -Wall -Wextra -Wpedantic -Werror -ffunction-sections -fdata-sections)
    endif()
endif()

# The host mock simulator is used by both the C99 unit tests and the compilable
# examples, so it must exist whenever either of them is enabled. Defining it here
# (instead of inside tests/c) keeps examples buildable in stripped CI builds that
# set -DBQ28Z_BUILD_TESTS=OFF.
if(BQ28Z_BUILD_TESTS OR BQ28Z_BUILD_EXAMPLES)
    add_library(mock_bq28z610 STATIC tests/c/mock_bq28z610.c)
    target_link_libraries(mock_bq28z610 PUBLIC bq28z::core)
    target_include_directories(mock_bq28z610 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests/c)
    target_compile_features(mock_bq28z610 PUBLIC c_std_99)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(mock_bq28z610 PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endif()

add_subdirectory(port/stm32g0b1)

if(BQ28Z_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/c)
endif()

if(BQ28Z_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
