/*
 * Derived from 78/xiaozhi-esp32 (MIT).
 * SPDX-License-Identifier: MIT
 */
#include "XiaozhiAudioProcessor.hpp"
#include <algorithm>
#include "esp_heap_caps.h"
#include "esp_log.h"

namespace esp_brookesia::apps {

XiaozhiAudioProcessor::~XiaozhiAudioProcessor() { shutdown(); }

bool XiaozhiAudioProcessor::initialize()
{
    std::lock_guard lock(mutex_);
    if (ready_) return true;
    models_ = esp_srmodel_init("model");
    const char *name = models_ ? esp_srmodel_filter(models_, ESP_WN_PREFIX, "nihaoxiaozhi") : nullptr;
    wake_ = name ? esp_wn_handle_from_name(name) : nullptr;
    wake_model_ = wake_ ? wake_->create(name, DET_MODE_90) : nullptr;
    const int wake_size = wake_model_ ? wake_->get_samp_chunksize(wake_model_) : 0;
    if (wake_size > 0 && wake_->get_samp_rate(wake_model_) == SAMPLE_RATE &&
        wake_->get_channel_num(wake_model_) == 1) {
        wake_pcm_.resize(wake_size);
        cache_.resize(PRE_ROLL);
    } else {
        ESP_LOGW("c5_voice", "WakeNet9s model unavailable; Talk remains available");
    }
    aec_ = aec_create(SAMPLE_RATE, 4, 1, AEC_MODE_SR_LOW_COST);
    const int chunk = aec_ ? aec_get_chunksize(aec_) : 0;
    // Round up so all three arrays start on a 16-byte boundary.
    const size_t stride = chunk > 0 ? (static_cast<size_t>(chunk) + 7) & ~size_t(7) : 0;
    if (stride)
        aec_pcm_ = static_cast<int16_t *>(heap_caps_aligned_alloc(16, 3 * stride * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    aec_size_ = aec_pcm_ ? chunk : 0;
    if (!aec_size_) ESP_LOGW("c5_voice", "AEC unavailable; microphone audio will be unfiltered");
    vad_ = vad_create_with_param(VAD_MODE_1, SAMPLE_RATE, 30, 90, 450);
    ready_ = true;
    ESP_LOGI("c5_voice", "WakeNet9s chunk=%d, AEC chunk=%u, mono PCM %lu Hz",
             wake_size, static_cast<unsigned>(aec_size_), static_cast<unsigned long>(SAMPLE_RATE));
    return true;
}

void XiaozhiAudioProcessor::release()
{
    if (wake_model_) wake_->destroy(wake_model_);
    if (models_) esp_srmodel_deinit(models_);
    if (aec_) aec_destroy(aec_);
    if (vad_) vad_destroy(vad_);
    heap_caps_free(aec_pcm_);
    aec_pcm_ = nullptr;
    aec_ = nullptr;
    vad_ = nullptr;
    models_ = nullptr;
    wake_ = nullptr;
    wake_model_ = nullptr;
    std::vector<int16_t>().swap(wake_pcm_);
    std::vector<int16_t>().swap(cache_);
    aec_size_ = aec_used_ = wake_used_ = cache_next_ = cache_count_ = pcm_used_ = 0;
    wake_enabled_ = voice_enabled_ = speaking_ = false;
}

bool XiaozhiAudioProcessor::shutdown()
{
    std::lock_guard lock(mutex_);
    ready_ = false;
    release();
    return true;
}

bool XiaozhiAudioProcessor::feed(const int16_t *input, size_t frames)
{
    if (!input || !frames) return false;
    std::unique_lock lock(mutex_);
    if (!ready_) return false;
    const size_t stride = (aec_size_ + 7) & ~size_t(7);
    for (size_t i = 0; i < frames; ++i) {
        const int16_t *output = input + i * INPUT_CHANNELS;
        size_t count = 1;
        if (aec_size_) {
            aec_pcm_[aec_used_] = output[0];
            aec_pcm_[stride + aec_used_] = output[1];
            if (++aec_used_ < aec_size_) continue;
            aec_process(aec_, aec_pcm_, aec_pcm_ + stride, aec_pcm_ + 2 * stride);
            output = aec_pcm_ + 2 * stride;
            count = aec_size_;
            aec_used_ = 0;
        }
        for (size_t n = 0; n < count; ++n) {
            const int16_t sample = output[n];
            if (wake_enabled_) {
                cache_[cache_next_] = sample;
                cache_next_ = (cache_next_ + 1) % cache_.size();
                cache_count_ = std::min(cache_count_ + 1, cache_.size());
                wake_pcm_[wake_used_++] = sample;
                if (wake_used_ == wake_pcm_.size()) {
                    wake_used_ = 0;
                    if (wake_->detect(wake_model_, wake_pcm_.data()) == WAKENET_DETECTED) {
                        wake_enabled_ = false;
                        const char *name = wake_->get_word_name(wake_model_, 1);
                        auto callback = on_wake_;
                        const std::string word = name ? name : "你好小智";
                        lock.unlock();
                        if (callback) callback(word);
                        lock.lock();
                        if (!ready_) return false;
                    }
                }
            }
            if (!voice_enabled_) continue;
            pcm_[pcm_used_++] = sample;
            if (pcm_used_ % (PCM_FRAME_SAMPLES / 2) == 0 && vad_) {
                const bool speech = vad_process_with_trigger(vad_, pcm_.data() + pcm_used_ - PCM_FRAME_SAMPLES / 2) == VAD_SPEECH;
                if (speech != speaking_) {
                    speaking_ = speech;
                    auto callback = on_vad_;
                    lock.unlock();
                    if (callback) callback(speech);
                    lock.lock();
                    if (!ready_) return false;
                }
            }
            if (pcm_used_ == PCM_FRAME_SAMPLES) {
                pcm_used_ = 0;
                auto callback = on_pcm_;
                lock.unlock();
                if (callback) callback(pcm_.data(), pcm_.size());
                lock.lock();
                if (!ready_) return false;
            }
        }
    }
    return true;
}

bool XiaozhiAudioProcessor::enableWakeWord(bool enable)
{
    std::lock_guard lock(mutex_);
    if (!ready_) return false;
    if (enable && !wake_enabled_ && !wake_pcm_.empty()) {
        wake_used_ = cache_next_ = cache_count_ = 0;
        wake_enabled_ = true;
    } else if (!enable) wake_enabled_ = false;
    // A missing model leaves manual Talk available.
    return true;
}

bool XiaozhiAudioProcessor::enableVoiceProcessing(bool enable)
{
    std::lock_guard lock(mutex_);
    if (!ready_) return false;
    if (enable != voice_enabled_) {
        pcm_used_ = 0;
        speaking_ = false;
        if (vad_) vad_reset_trigger(vad_);
        voice_enabled_ = enable;
    }
    return true;
}

bool XiaozhiAudioProcessor::takeWakeWordPcm(std::vector<int16_t> &pcm)
{
    std::lock_guard lock(mutex_);
    pcm.resize(cache_count_);
    if (pcm.empty()) return false;
    const size_t start = (cache_next_ + cache_.size() - cache_count_) % cache_.size();
    for (size_t i = 0; i < cache_count_; ++i) pcm[i] = cache_[(start + i) % cache_.size()];
    cache_count_ = 0;
    return true;
}

void XiaozhiAudioProcessor::setWakeWordCallback(WakeWordCallback callback)
{
    std::lock_guard lock(mutex_);
    on_wake_ = std::move(callback);
}

void XiaozhiAudioProcessor::setPcmFrameCallback(PcmFrameCallback callback)
{
    std::lock_guard lock(mutex_);
    on_pcm_ = std::move(callback);
}

void XiaozhiAudioProcessor::setVadCallback(VadCallback callback)
{
    std::lock_guard lock(mutex_);
    on_vad_ = std::move(callback);
}

}
