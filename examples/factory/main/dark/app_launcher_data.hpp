/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "systems/phone/widgets/app_launcher/esp_brookesia_app_launcher.hpp"

namespace esp_brookesia::systems::phone {

constexpr AppLauncherIcon::Data STYLESHEET_368_448_DARK_APP_LAUNCHER_ICON_DATA = {
    .main = {
        .size = gui::StyleSize::RECT(150, 174),
        .layout_row_pad = 8,
    },
    .image = {
        .default_size = gui::StyleSize::SQUARE(112),
        .press_size = gui::StyleSize::SQUARE(102),
    },
    .label = {
        .text_font = gui::StyleFont::SIZE(22),
        .text_color = gui::StyleColor::COLOR(0xFFFFFF),
    },
};

constexpr AppLauncherData STYLESHEET_368_448_DARK_APP_LAUNCHER_DATA = {
    .main = {
        .y_start = 0,
        .size = gui::StyleSize::RECT_PERCENT(100, 100),
    },
    .table = {
        .default_num = 1,
        .size = gui::StyleSize::RECT(344, 344),
    },
    .indicator = {
        .main_size = gui::StyleSize::RECT_W_PERCENT(100, 20),
        .main_layout_column_pad = 8,
        .main_layout_bottom_offset = 14,
        .spot_inactive_size = gui::StyleSize::SQUARE(8),
        .spot_active_size = gui::StyleSize::RECT(22, 8),
        .spot_inactive_background_color = gui::StyleColor::COLOR(0xC6C6C6),
        .spot_active_background_color = gui::StyleColor::COLOR(0xFFFFFF),
    },
    .icon = STYLESHEET_368_448_DARK_APP_LAUNCHER_ICON_DATA,
    .flags = {
        .enable_table_scroll_anim = 0,
    },
};


static_assert(STYLESHEET_368_448_DARK_APP_LAUNCHER_DATA.table.size.width /
              STYLESHEET_368_448_DARK_APP_LAUNCHER_ICON_DATA.main.size.width == 2);
static_assert(STYLESHEET_368_448_DARK_APP_LAUNCHER_DATA.table.size.height /
              STYLESHEET_368_448_DARK_APP_LAUNCHER_ICON_DATA.main.size.height == 1);

} // namespace esp_brookesia::systems::phone
