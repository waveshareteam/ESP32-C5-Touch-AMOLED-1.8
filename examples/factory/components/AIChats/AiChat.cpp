// SPDX-License-Identifier: Apache-2.0
#include "AiChat.hpp"
#include "app_support.hpp"

#include <new>

LV_IMAGE_DECLARE(img_app_aichats);
LV_FONT_DECLARE(font_puhui_20_4);

namespace esp_brookesia::apps {

static bool isActive(AiChatBackend::State state)
{
    return state == AiChatBackend::State::Connecting ||
           state == AiChatBackend::State::Listening ||
           state == AiChatBackend::State::Speaking;
}

AiChat *AiChat::requestInstance(AiChatBackend *backend)
{
    static AiChat *instance = new (std::nothrow) AiChat(backend);
    return instance;
}

AiChat::AiChat(AiChatBackend *backend)
    : App("AI Chat", &img_app_aichats, true, false, false), backend_(backend)
{
}

bool AiChat::run()
{
    root_ = app_ui::screen("AI Chat", onAction, this);
    auto *icon = lv_image_create(root_);
    lv_image_set_src(icon, &img_app_aichats);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 92);

    status_ = app_ui::label(root_, backend_ ? "Ready" : "Not connected", 18, 225, 332,
                            &font_puhui_20_4);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_CENTER, 0);
    auto *panel = app_ui::box(root_, 18, 267, 332, 91);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    message_ = app_ui::label(panel, backend_ ? "" : "Waiting for Xiaozhi integration.",
                            12, 12, 308, &font_puhui_20_4);
    lv_obj_set_style_text_align(message_, LV_TEXT_ALIGN_CENTER, 0);

    if (backend_) {
        action_button_ = app_ui::button(root_, "Talk", 74, 376, 220, 52, 1, onAction, this, true);
        timer_ = lv_timer_create(poll, 200, this);
        if (!timer_) { close(); return false; }
        refresh();
    }
    return true;
}

void AiChat::onAction(lv_event_t *event)
{
    auto *app = static_cast<AiChat *>(lv_event_get_user_data(event));
    if (app_ui::action(event) == 0) {
        app->back();
        return;
    }
    if (!app->backend_) return;
    if (isActive(app->backend_->snapshot().state)) app->backend_->requestStop();
    else app->backend_->requestStart();
    app->refresh();
}

void AiChat::poll(lv_timer_t *timer)
{
    static_cast<AiChat *>(lv_timer_get_user_data(timer))->refresh();
}

void AiChat::refresh()
{
    auto view = backend_->snapshot();
    view.status[sizeof(view.status) - 1] = 0;
    view.message[sizeof(view.message) - 1] = 0;
    const char *state = "Ready";
    switch (view.state) {
    case AiChatBackend::State::Idle: break;
    case AiChatBackend::State::Connecting: state = "Connecting..."; break;
    case AiChatBackend::State::Listening: state = "Listening"; break;
    case AiChatBackend::State::Speaking: state = "Speaking"; break;
    case AiChatBackend::State::Error: state = "Session error"; break;
    }
    app_ui::text(status_, view.status[0] ? view.status : state);
    app_ui::text(message_, view.message);
    app_ui::text(lv_obj_get_child(action_button_, 0), isActive(view.state) ? "Stop" : "Talk");
}

bool AiChat::pause()
{
    if (timer_) lv_timer_pause(timer_);
    if (backend_ && root_) backend_->requestStop();
    return true;
}

bool AiChat::resume()
{
    if (timer_) { refresh(); lv_timer_resume(timer_); }
    return true;
}

bool AiChat::close()
{
    pause();
    if (timer_) { lv_timer_delete(timer_); timer_ = nullptr; }
    if (root_) { lv_obj_delete(root_); root_ = nullptr; }
    status_ = message_ = action_button_ = nullptr;
    return true;
}

} // namespace esp_brookesia::apps
