cmake_minimum_required(VERSION 3.16)

add_library(bq28z_proto STATIC
    src/bq28z_proto.c
)
add_library(bq28z::proto ALIAS bq28z_proto)

target_include_directories(bq28z_proto PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(bq28z_proto PUBLIC bq28z::core)
target_compile_features(bq28z_proto PUBLIC c_std_99)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bq28z_proto PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
