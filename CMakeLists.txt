cmake_minimum_required(VERSION 3.16)
project(stm32g0_bq28z_hub C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_subdirectory(firmware/libbq28z)
add_subdirectory(firmware/libbq28z_proto)
add_subdirectory(firmware/port_stm32g0b1)

option(BQ28Z_BUILD_TESTS "Build C99 mock simulator and unit tests" ON)
if(BQ28Z_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/c)
endif()
