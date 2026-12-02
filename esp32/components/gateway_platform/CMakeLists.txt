idf_component_register(
    SRCS "gateway_runtime.c" "uart_port.c" "wifi_station.c"
         "mqtt_transport.c" "https_download.c" "firmware_store.c"
         "gateway_health.c" "gateway_health_state.c" "gateway_settings.c" "gateway_config.c" "gateway_diagnostics.c"
    INCLUDE_DIRS "include"
    REQUIRES gateway_common
    PRIV_REQUIRES esp_driver_uart esp_wifi esp_netif esp_event nvs_flash
                  espressif__mqtt esp_timer mbedtls esp_system esp_hw_support esp_http_client
                  esp_partition freertos log esp_hal_gpio)
