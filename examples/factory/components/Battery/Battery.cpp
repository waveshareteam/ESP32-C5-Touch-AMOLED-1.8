#include "Battery.hpp"
#include "battery_service.hpp"
#include "esp_timer.h"
#include <cstdio>
#include <new>
LV_IMAGE_DECLARE(img_app_battery);

using namespace app_ui;
namespace esp_brookesia::apps {
Battery *Battery::instance_;
Battery *Battery::requestInstance()
{
    if (!instance_) instance_ = new(std::nothrow) Battery;
    return instance_;
}
Battery::Battery(): App("Battery", &img_app_battery, true, false, false) {}

bool Battery::run()
{
    root_ = screen("Battery", event, this);
    overview_ = box(root_, 18, 88, 332, 322);
    label(overview_, "AXP2101", 22, 18, 288, &lv_font_montserrat_18, MUTED);
    percent_ = label(overview_, "--%", 22, 57, 288, &lv_font_montserrat_32);
    state_ = label(overview_, "Reading gauge...", 22, 118, 288, &lv_font_montserrat_22);
    bar_ = lv_bar_create(overview_);
    lv_obj_set_pos(bar_, 22, 158); lv_obj_set_size(bar_, 288, 18);
    lv_bar_set_range(bar_, 0, 100);
    lv_obj_set_style_bg_color(bar_, lv_color_hex(0xe5ecf8), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_, lv_color_hex(0x28a878), LV_PART_INDICATOR);
    label(overview_, "Voltage", 22, 211, 128, &lv_font_montserrat_18, MUTED);
    label(overview_, "USB input", 176, 211, 136, &lv_font_montserrat_18, MUTED);
    voltage_ = label(overview_, "-- V", 22, 254, 142, &lv_font_montserrat_24);
    usb_ = label(overview_, "--", 176, 254, 140, &lv_font_montserrat_24);
    refresh();
    timer_ = lv_timer_create(poll, 1000, this);
    if (!timer_) { close(); return false; }
    return true;
}

void Battery::refresh()
{
    const auto sample = battery_service_snapshot();
    const auto state = battery_state(sample, esp_timer_get_time());
    const bool valid = battery_has_values(state);
    text(state_, battery_state_text(state));
    char value[48];
    if (valid) {
        std::snprintf(value, sizeof(value), "%u%%", sample.data.percent);
        text(percent_, value);
        lv_obj_remove_flag(bar_, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(bar_, sample.data.percent, LV_ANIM_OFF);
    } else {
        text(percent_, "--%");
        lv_obj_add_flag(bar_, LV_OBJ_FLAG_HIDDEN);
    }
    const bool fresh = state != BatteryState::Reading && state != BatteryState::Unavailable;
    if (fresh && sample.data.present && sample.data.voltage_mv) {
        std::snprintf(value, sizeof(value), "%.3f V", sample.data.voltage_mv / 1000.0);
        text(voltage_, value);
    } else text(voltage_, "-- V");
    text(usb_, !fresh ? "--" : sample.data.usb_good ? "Online" :
                sample.data.usb_present ? "Detected" : "Offline");
}

void Battery::event(lv_event_t *e)
{
    auto *self = static_cast<Battery *>(lv_event_get_user_data(e));
    if (action(e) == 0) self->back();
}

void Battery::poll(lv_timer_t *timer) { static_cast<Battery *>(lv_timer_get_user_data(timer))->refresh(); }
bool Battery::pause() { if (timer_) lv_timer_pause(timer_); return true; }
bool Battery::resume() { refresh(); if (timer_) lv_timer_resume(timer_); return true; }
bool Battery::close()
{
    if (timer_) { lv_timer_delete(timer_); timer_ = nullptr; }
    if (root_) lv_obj_delete(root_);
    root_ = nullptr;
    return true;
}
}
