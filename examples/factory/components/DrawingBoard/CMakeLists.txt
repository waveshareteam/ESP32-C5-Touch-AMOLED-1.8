idf_component_register(SRCS "DrawingBoard.cpp" "assets/image_draw.c"
    INCLUDE_DIRS "." REQUIRES brookesia_core lvgl factory_board)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
