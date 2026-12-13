idf_component_register(SRCS "pdmx_store.c"
                       INCLUDE_DIRS "include"
                       REQUIRES pdmx_core
                       PRIV_REQUIRES nvs_flash)
