idf_component_register(SRCS "pdmx_web.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_http_server pdmx_net pdmx_core app_update esp_app_format)
