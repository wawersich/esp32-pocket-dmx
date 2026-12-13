# Host (PC) tests for pdmx_core. Build and run with tools/host_tests.sh.
cmake_minimum_required(VERSION 3.16)
project(pdmx_host_tests C)

get_filename_component(REPO ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)

# Unity comes from ESP-IDF, cJSON from the component manager download.
if(DEFINED ENV{IDF_PATH})
    set(IDF_PATH $ENV{IDF_PATH})
else()
    set(IDF_PATH $ENV{HOME}/.espressif/v6.1.1/esp-idf)
endif()
set(UNITY_DIR ${IDF_PATH}/components/unity/unity/src)
set(CJSON_DIR ${REPO}/managed_components/espressif__cjson/cJSON)

if(NOT EXISTS ${UNITY_DIR}/unity.c)
    message(FATAL_ERROR "Unity not found in ${UNITY_DIR}. Set IDF_PATH to the ESP-IDF directory.")
endif()
if(NOT EXISTS ${CJSON_DIR}/cJSON.c)
    message(FATAL_ERROR "cJSON not found in ${CJSON_DIR}. Run 'idf.py reconfigure' (or build) once so the component manager downloads it.")
endif()

add_executable(pdmx_core_tests
    test_core.c
    ${REPO}/components/pdmx_core/pdmx_core.c
    ${UNITY_DIR}/unity.c
    ${CJSON_DIR}/cJSON.c)
target_include_directories(pdmx_core_tests PRIVATE
    ${REPO}/components/pdmx_core/include ${UNITY_DIR} ${CJSON_DIR})
target_compile_options(pdmx_core_tests PRIVATE -Wall -Wextra -Werror -std=gnu17 -g -fsanitize=address,undefined)
target_link_options(pdmx_core_tests PRIVATE -fsanitize=address,undefined)
# same limit as the firmware (sdkconfig.defaults)
target_compile_definitions(pdmx_core_tests PRIVATE UNITY_INCLUDE_DOUBLE CJSON_NESTING_LIMIT=16)
target_link_libraries(pdmx_core_tests m)
# cJSON and Unity are third-party: build them without our strict warnings
set_source_files_properties(${UNITY_DIR}/unity.c ${CJSON_DIR}/cJSON.c PROPERTIES COMPILE_OPTIONS "-w")
