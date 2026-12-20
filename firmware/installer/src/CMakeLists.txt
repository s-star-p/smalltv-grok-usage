idf_component_register(
    SRCS "main.c" "relay.c"
    INCLUDE_DIRS "."
    REQUIRES esp_http_server esp_wifi nvs_flash esp_netif app_update spi_flash mbedtls esp_driver_spi esp_driver_gpio esp_timer
)
