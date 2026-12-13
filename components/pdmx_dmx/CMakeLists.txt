idf_component_register(SRCS "pdmx_dmx.c"
                       INCLUDE_DIRS "include"
                       REQUIRES pdmx_core
                       PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_driver_rmt esp_timer)
