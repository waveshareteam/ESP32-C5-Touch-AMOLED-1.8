idf_component_register(
    SRCS "esp32-c5-touch-amoled-1.8.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "priv_include"
    REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_spi esp_driver_sdspi esp_io_expander_tca9554 esp_lcd esp_lcd_co5300 fatfs sdmmc esp_timer esp_codec_dev
    PRIV_REQUIRES
)
