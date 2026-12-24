cmake_minimum_required(VERSION 3.16)
set(IDF_TARGET "esp32c5")
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(LVGL_Test)

# Select the official stacked layout for the 368 px portrait screen.
# Generate a build-local variant without editing managed_components.
idf_component_get_property(lvgl_dir lvgl__lvgl COMPONENT_DIR)
idf_component_get_property(lvgl_target lvgl__lvgl COMPONENT_LIB)
set(widgets_dir "${lvgl_dir}/demos/widgets")
set(original "${widgets_dir}/lv_demo_widgets_components.c")
set(adapted "${CMAKE_CURRENT_BINARY_DIR}/widgets_368.c")
file(READ "${original}" layout)
string(REPLACE "LV_HOR_RES <= 320" "LV_HOR_RES <= 368" layout "${layout}")
file(CONFIGURE OUTPUT "${adapted}" CONTENT "${layout}" @ONLY)
get_target_property(lvgl_sources ${lvgl_target} SOURCES)
list(FILTER lvgl_sources EXCLUDE REGEX "lv_demo_widgets_components[.]c$")
set_property(TARGET ${lvgl_target} PROPERTY SOURCES "${lvgl_sources};${adapted}")
set_source_files_properties("${adapted}" TARGET_DIRECTORY ${lvgl_target}
                            PROPERTIES INCLUDE_DIRECTORIES "${widgets_dir}")

