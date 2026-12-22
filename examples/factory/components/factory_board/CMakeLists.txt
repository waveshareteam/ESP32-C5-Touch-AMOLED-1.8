idf_component_register(SRCS "board.cpp" "display.cpp" INCLUDE_DIRS "include"
    REQUIRES esp32-c5-touch-amoled-1.8 waveshare__qmi8658 esp_lvgl_adapter esp_lcd_touch_cst816s
    PRIV_REQUIRES nvs_flash esp_event esp_wifi esp_netif fatfs esp_timer waveshare__pcf85063a)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
