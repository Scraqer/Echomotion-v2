idf_component_register(
    SRCS "main.cpp" "ble_service.cpp" "history_store.cpp"
    INCLUDE_DIRS "."
    REQUIRES bt esp_adc esp_driver_gpio esp_hw_support esp_pm esp_system
            esp_timer freertos nvs_flash littlefs
)
