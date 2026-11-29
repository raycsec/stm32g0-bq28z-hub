cmake_minimum_required(VERSION 3.16)

# Strip -DNDEBUG / /DNDEBUG so assert() stays active in Release builds
foreach(flag_var CMAKE_C_FLAGS CMAKE_C_FLAGS_RELEASE CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL)
    string(REGEX REPLACE "(-|/)DNDEBUG" "" ${flag_var} "${${flag_var}}")
endforeach()

if(BQ28Z_ENABLE_EXT_STATUS AND BQ28Z_ENABLE_SECURITY AND BQ28Z_ENABLE_DF_READ
   AND BQ28Z_ENABLE_DF_WRITE AND BQ28Z_ENABLE_ROM_DUMP AND BQ28Z_ENABLE_ROM_FLASH
   AND BQ28Z_ENABLE_USB_PROTO AND BQ28Z_ENABLE_I2C_SW)
    add_executable(test_libbq28z test_libbq28z.c)
    target_link_libraries(test_libbq28z PRIVATE bq28z::core bq28z::proto bq28z::sw_i2c bq28z::usb_cdc mock_bq28z610)
    target_compile_features(test_libbq28z PRIVATE c_std_99)
    add_test(NAME c99_libbq28z_unit_tests COMMAND test_libbq28z)
endif()

if(NOT BQ28Z_ENABLE_EXT_STATUS AND NOT BQ28Z_ENABLE_SECURITY AND NOT BQ28Z_ENABLE_DF_READ
   AND NOT BQ28Z_ENABLE_DF_WRITE AND NOT BQ28Z_ENABLE_ROM_DUMP AND NOT BQ28Z_ENABLE_ROM_FLASH
   AND BQ28Z_ENABLE_USB_PROTO)
    add_executable(test_minimal_ro test_minimal_ro.c)
    target_link_libraries(test_minimal_ro PRIVATE bq28z::core bq28z::proto mock_bq28z610)
    target_compile_features(test_minimal_ro PRIVATE c_std_99)
    add_test(NAME c99_minimal_ro_test COMMAND test_minimal_ro)
endif()

if(BQ28Z_ENABLE_USB_PROTO)
    add_executable(bq28z_host_sim host_sim.c)
    target_link_libraries(bq28z_host_sim PRIVATE bq28z::core bq28z::proto mock_bq28z610)
    target_compile_features(bq28z_host_sim PRIVATE c_std_99)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    foreach(t test_libbq28z test_minimal_ro bq28z_host_sim)
        if(TARGET ${t})
            target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
        endif()
    endforeach()
elseif(MSVC)
    foreach(t test_libbq28z test_minimal_ro bq28z_host_sim)
        if(TARGET ${t})
            target_compile_options(${t} PRIVATE /W4 /UNDEBUG)
        endif()
    endforeach()
endif()
