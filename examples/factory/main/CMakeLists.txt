idf_component_register(SRCS "main.cpp" "factory_inspection.cpp" "factory_ble_scan.cpp" INCLUDE_DIRS "."
    REQUIRES factory_board brookesia_core Settings AIChats DrawingBoard
             Photos Weather Music Sensor MicTest ButtonTest DisplayTest
             VideoPlayer APP_chipmunk2d network_service Battery esp_timer
    PRIV_REQUIRES bsp_extra nvs_flash esp_wifi bt)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
