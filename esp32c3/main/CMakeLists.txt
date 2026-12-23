idf_component_register(SRCS "bridge.c" "../../common/env.c"
    INCLUDE_DIRS "../../common"
    REQUIRES esp_wifi esp_netif esp_event nvs_flash mqtt esp_driver_uart esp_timer)
