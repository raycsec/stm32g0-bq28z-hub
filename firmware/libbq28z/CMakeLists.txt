cmake_minimum_required(VERSION 3.16)

add_library(bq28z_core STATIC
    src/bq28z_profile.c
    src/bq28z_core.c
    src/bq28z_info.c
    src/bq28z_sec.c
    src/bq28z_df.c
    src/bq28z_rom.c
)
add_library(bq28z::core ALIAS bq28z_core)

target_include_directories(bq28z_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(bq28z_core PUBLIC c_std_99)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bq28z_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
