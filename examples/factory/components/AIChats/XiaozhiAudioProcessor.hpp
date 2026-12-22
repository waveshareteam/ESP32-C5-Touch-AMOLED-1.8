/*
 * Derived from 78/xiaozhi-esp32 (MIT).
 * SPDX-License-Identifier: MIT
 */
#pragma once
#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "esp_aec.h"
#include "esp_vad.h"
#include "esp_wn_models.h"
#include "model_path.h"

namespace esp_brookesia::apps {

class XiaozhiAudioProcessor {
public:
    static constexpr uint32_t SAMPLE_RATE = 16000;
    static constexpr size_t INPUT_CHANNELS = 2;
    static constexpr size_t PCM_FRAME_SAMPLES = 960;

    using WakeWordCallback = std::function<void(const std::string &)>;
    using PcmFrameCallback = std::function<void(const int16_t *, size_t)>;
    using VadCallback = std::function<void(bool)>;

    ~XiaozhiAudioProcessor();
    bool initialize();
    bool shutdown();
    bool feed(const int16_t *mic_and_reference, size_t frames);
    bool enableWakeWord(bool enable);
    bool enableVoiceProcessing(bool enable);
    bool isReady() const { return ready_.load(); }
    bool takeWakeWordPcm(std::vector<int16_t> &pcm);
    void setWakeWordCallback(WakeWordCallback callback);
    void setPcmFrameCallback(PcmFrameCallback callback);
    void setVadCallback(VadCallback callback);

private:
    void release();
    static constexpr size_t PRE_ROLL = 2 * SAMPLE_RATE;
    std::mutex mutex_;
    std::atomic<bool> ready_{false};
    bool wake_enabled_ = false, voice_enabled_ = false, speaking_ = false;
    srmodel_list_t *models_ = nullptr;
    const esp_wn_iface_t *wake_ = nullptr;
    model_iface_data_t *wake_model_ = nullptr;
    aec_handle_t *aec_ = nullptr;
    vad_handle_t vad_ = nullptr;
    int16_t *aec_pcm_ = nullptr;
    size_t aec_size_ = 0, aec_used_ = 0;
    std::vector<int16_t> wake_pcm_, cache_;
    size_t wake_used_ = 0, cache_next_ = 0, cache_count_ = 0;
    std::array<int16_t, PCM_FRAME_SAMPLES> pcm_{};
    size_t pcm_used_ = 0;
    WakeWordCallback on_wake_;
    PcmFrameCallback on_pcm_;
    VadCallback on_vad_;
};

}
