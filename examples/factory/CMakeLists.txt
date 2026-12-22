cmake_minimum_required(VERSION 3.16)
set(IDF_TARGET esp32c5)
set(EXTRA_COMPONENT_DIRS "../esp-idf/components/esp32-c5-touch-amoled-1.8")
list(APPEND EXCLUDE_COMPONENTS Games)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(c5_touch_amoled_factory VERSION 0.1.5)

# Music and Xiaozhi UI use the 20 px Chinese text font; other font sizes and emoji are unused.
idf_component_get_property(font_lib 78__xiaozhi-fonts COMPONENT_LIB)
idf_component_get_property(font_dir 78__xiaozhi-fonts COMPONENT_DIR)
set_property(TARGET ${font_lib} PROPERTY SOURCES "${font_dir}/src/font_puhui_20_4.c")
