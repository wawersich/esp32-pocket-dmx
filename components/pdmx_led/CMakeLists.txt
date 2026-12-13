idf_component_register(SRCS "pdmx_led.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES pdmx_core esp_driver_gpio esp_driver_rmt)
