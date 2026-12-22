// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace esp_brookesia::apps {

class AiChatBackend {
public:
    enum class State { Idle, Connecting, Listening, Speaking, Error };

    struct Snapshot {
        State state = State::Idle;
        char status[96]{};
        char message[256]{};
    };

    virtual ~AiChatBackend() = default;

    // Called on the LVGL task. Publish Connecting (or Error), queue work,
    // and return promptly. Publish Idle again once a session ends.
    virtual void requestStart() = 0;
    // Idempotent. Cancel the current session, including network and audio work.
    virtual void requestStop() = 0;
    // Return a thread-safe copy. Never wait for audio, the network, or LVGL.
    virtual Snapshot snapshot() const = 0;
};

} // namespace esp_brookesia::apps
