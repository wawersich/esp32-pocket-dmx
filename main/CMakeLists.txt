idf_component_register(SRCS "main.c" "app.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES pdmx_core pdmx_dmx pdmx_store pdmx_net pdmx_web pdmx_led
                                     esp_driver_tsens esp_timer esp_app_format nvs_flash app_update)

# test build that crashes 3 s after start, to check that an update falls back to the old firmware
if(PDMX_TEST_CRASH)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PDMX_TEST_CRASH=1)
endif()

# The page is embedded gzip-compressed and served with Content-Encoding: gzip.
idf_build_get_property(python PYTHON)
set(page ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html)
set(page_gz ${CMAKE_CURRENT_BINARY_DIR}/index.html.gz)
add_custom_command(OUTPUT ${page_gz}
                   COMMAND ${python} ${PROJECT_DIR}/tools/gzip_file.py ${page} ${page_gz}
                   DEPENDS ${page} ${PROJECT_DIR}/tools/gzip_file.py
                   VERBATIM)
target_add_binary_data(${COMPONENT_LIB} ${page_gz} BINARY)
