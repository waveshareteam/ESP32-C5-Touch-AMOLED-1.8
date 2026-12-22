set(PROJ_SRC ${CMAKE_CURRENT_LIST_DIR})

set(XIAOZHI_SRCS
    "XiaozhiActivationClient.cpp"
    "XiaozhiActivationPrompt.cpp"
    "XiaozhiApp.cpp"
    "XiaozhiAudioProcessor.cpp"
    "XiaozhiClient.cpp"
    "XiaozhiLocalization.cpp"
    "XiaozhiUi.cpp"
    "assets/img_app_aichats.c"
    "third_party/xiaozhi_esp32/ogg_demuxer.cc"
)

idf_component_register(
    SRCS ${XIAOZHI_SRCS}
    INCLUDE_DIRS ${PROJ_SRC}
    REQUIRES brookesia_core bsp_extra factory_board esp_audio_codec esp_audio_effects esp-sr
             xiaozhi-fonts esp_event esp_netif esp_xiaozhi nvs_flash esp_wifi
    PRIV_REQUIRES network_service Settings app_update esp_http_client cjson efuse esp_hw_support
                  esp_app_format esp_partition esp_timer mbedtls mcp-c-sdk spi_flash
)

set_source_files_properties(
    ${XIAOZHI_SRCS}
    PROPERTIES
        COMPILE_FLAGS "-Wno-missing-field-initializers"
)
