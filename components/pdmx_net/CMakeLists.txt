idf_component_register(SRCS "pdmx_net.c" "pdmx_dns.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_wifi esp_netif esp_event esp_timer lwip pdmx_store pdmx_core)
