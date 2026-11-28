cmake_minimum_required(VERSION 3.16)

add_library(bq28z_sw_i2c STATIC
    src/i2c_sw_bitbang.c
)
add_library(bq28z::sw_i2c ALIAS bq28z_sw_i2c)
target_include_directories(bq28z_sw_i2c PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(bq28z_sw_i2c PUBLIC bq28z::core)
target_compile_features(bq28z_sw_i2c PUBLIC c_std_99)

add_library(bq28z_usb_cdc STATIC
    src/usb_cdc_service.c
)
add_library(bq28z::usb_cdc ALIAS bq28z_usb_cdc)
target_include_directories(bq28z_usb_cdc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(bq28z_usb_cdc PUBLIC bq28z::proto)
target_compile_features(bq28z_usb_cdc PUBLIC c_std_99)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bq28z_sw_i2c PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(bq28z_usb_cdc PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

option(BQ28Z_BUILD_STM32G0_APP "Build STM32G0B1 firmware target (requires STM32CubeG0 HAL)" OFF)
if(BQ28Z_BUILD_STM32G0_APP)
    add_executable(stm32g0_bq28z_hub
        src/main.c
        src/i2c_hw_stm32g0.c
    )
    target_compile_definitions(stm32g0_bq28z_hub PRIVATE STM32G0B1xx)
    target_link_libraries(stm32g0_bq28z_hub PRIVATE bq28z::core bq28z::proto bq28z::sw_i2c bq28z::usb_cdc)
endif()
