cmake_minimum_required(VERSION 3.16)

add_library(mock_bq28z610 STATIC
    mock_bq28z610.c
)
target_link_libraries(mock_bq28z610 PUBLIC bq28z::core)
target_compile_features(mock_bq28z610 PUBLIC c_std_99)

add_executable(test_libbq28z
    test_libbq28z.c
)
target_link_libraries(test_libbq28z PRIVATE bq28z::core bq28z::proto bq28z::sw_i2c bq28z::usb_cdc mock_bq28z610)
target_compile_features(test_libbq28z PRIVATE c_std_99)
add_test(NAME c99_libbq28z_unit_tests COMMAND test_libbq28z)

add_executable(bq28z_host_sim
    host_sim.c
)
target_link_libraries(bq28z_host_sim PRIVATE bq28z::core bq28z::proto mock_bq28z610)
target_compile_features(bq28z_host_sim PRIVATE c_std_99)

# Tests must never be silently disabled: assert() IS the test harness here.
# A Release build implies -DNDEBUG, which strips every assertion (tests would
# pass vacuously) and turns assertion-only locals into -Werror=unused-variable.
# Strip -DNDEBUG from the configuration flag variables before any target is
# created in this directory, so it can never reach the test translation units.
foreach(_bq28z_cfg IN ITEMS CMAKE_C_FLAGS CMAKE_C_FLAGS_RELEASE CMAKE_C_FLAGS_DEBUG
                            CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL)
    string(REPLACE "-DNDEBUG" "" ${_bq28z_cfg} "${${_bq28z_cfg}}")
endforeach()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mock_bq28z610 PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(test_libbq28z PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(bq28z_host_sim PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
