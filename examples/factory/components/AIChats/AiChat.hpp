// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "AiChatBackend.hpp"
#include "systems/phone/esp_brookesia_phone_app.hpp"

namespace esp_brookesia::apps {

class AiChat final : public systems::phone::App {
public:
    // Supply the backend on the first call. The backend must outlive the application.
    static AiChat *requestInstance(AiChatBackend *backend = nullptr);

protected:
    bool init() override { return true; }
    bool run() override;
    bool back() override { return notifyCoreClosed(); }
    bool pause() override;
    bool resume() override;
    bool close() override;
    bool deinit() override { return close(); }

private:
    explicit AiChat(AiChatBackend *backend);
    static void onAction(lv_event_t *event);
    static void poll(lv_timer_t *timer);
    void refresh();

    AiChatBackend *const backend_;
    lv_obj_t *root_ = nullptr;
    lv_obj_t *status_ = nullptr;
    lv_obj_t *message_ = nullptr;
    lv_obj_t *action_button_ = nullptr;
    lv_timer_t *timer_ = nullptr;
};

} // namespace esp_brookesia::apps
