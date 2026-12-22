# AI Chat

The desktop icon opens a placeholder. Integrate the Xiaozhi backend by implementing [AiChatBackend](AiChatBackend.hpp) and passing a long-lived backend instance to the first `AiChat::requestInstance()` call in [main.cpp](../../main/main.cpp). Start and stop requests originate on the LVGL task and must return promptly. Publish UTF-8 status and dialogue through the thread-safe snapshot.

See the [integration notes](README_ZH.md) for the lifecycle contract and board verification steps.
