#include "bsp_board_extra.h"
#include "factory/board.h"
#include "esp_log.h"
#include "freertos/semphr.h"
#include <array>
#include <atomic>
#include <algorithm>
#include "esp_timer.h"
#include "driver/gpio.h"

namespace {
SemaphoreHandle_t control_mutex;
std::atomic<bsp_extra_audio_owner_t> owner{BSP_EXTRA_AUDIO_OWNER_NONE};
constexpr int MAX_SPEAKER_VOLUME = 100;
std::atomic<uint8_t> volume{MAX_SPEAKER_VOLUME};
esp_codec_dev_handle_t codec;
bool opened, capturing;
uint32_t session_rate;
portMUX_TYPE reference_lock = portMUX_INITIALIZER_UNLOCKED;
std::array<int16_t, 4800> reference{};
size_t reference_head, reference_count, reference_delay;
size_t reference_start_delay;

void reset_reference(uint32_t rate)
{
    portENTER_CRITICAL(&reference_lock);
    reference_head = reference_count = reference_delay = 0;
    reference_start_delay = rate * CONFIG_FACTORY_AEC_REFERENCE_DELAY_MS / 1000;
    portEXIT_CRITICAL(&reference_lock);
}

void queue_reference(const int16_t *samples, size_t frames)
{
    portENTER_CRITICAL(&reference_lock);
    if (!reference_count && !reference_delay) reference_delay = reference_start_delay;
    for (size_t i = 0; i < frames; ++i) {
        if (reference_count == reference.size()) {
            reference_head = (reference_head + 1) % reference.size();
            --reference_count;
        }
        reference[(reference_head + reference_count) % reference.size()] = samples[i * 2];
        ++reference_count;
    }
    portEXIT_CRITICAL(&reference_lock);
}
i2s_slot_mode_t app_channels = I2S_SLOT_MODE_MONO;
std::atomic<TaskHandle_t> app_task{nullptr};
std::atomic<bsp_extra_audio_owner_t> app_owner{BSP_EXTRA_AUDIO_OWNER_NONE};

bool voice_owner()
{
    const auto current=owner.load();
    return current==BSP_EXTRA_AUDIO_OWNER_XIAOZHI || current==BSP_EXTRA_AUDIO_OWNER_RECORDER ||
           current==BSP_EXTRA_AUDIO_OWNER_FACTORY_TEST;
}

esp_err_t codec_result(int result)
{
    return result == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t close_codecs()
{
    if (!opened) return ESP_OK;
    esp_codec_dev_set_out_mute(codec, true);
    const esp_err_t amp = bsp_audio_poweramp_enable(false);
    const esp_err_t result = codec_result(esp_codec_dev_close(codec));
    opened = capturing = false;
    return result != ESP_OK ? result : amp;
}

int session_output_volume(bsp_extra_audio_owner_t session_owner, bool capture, int requested_volume)
{
    // Xiaozhi's playback-only sessions are used for its prompts.
    const bool full_volume = session_owner == BSP_EXTRA_AUDIO_OWNER_FACTORY_TEST ||
                             (session_owner == BSP_EXTRA_AUDIO_OWNER_XIAOZHI && !capture);
    return full_volume ? MAX_SPEAKER_VOLUME : requested_volume;
}

esp_err_t open_codecs(uint32_t rate, bool capture)
{
    esp_codec_dev_sample_info_t fs{};
    fs.sample_rate = rate;
    fs.channel = BSP_AUDIO_VOICE_CHANNELS;
    fs.bits_per_sample = 16;

    const auto session_owner = owner.load();
    const int output_volume = session_output_volume(session_owner, capture, volume.load());
    esp_err_t result = codec_result(esp_codec_dev_open(codec, &fs));
    if (result == ESP_OK) result = codec_result(esp_codec_dev_set_out_vol(codec, output_volume));
    if (result == ESP_OK && capture) result = codec_result(esp_codec_dev_set_in_gain(codec, 24.0f));
    const bool mic_test = capture && session_owner == BSP_EXTRA_AUDIO_OWNER_RECORDER;
    if (result == ESP_OK) result = codec_result(esp_codec_dev_set_out_mute(codec, mic_test));
    if (result == ESP_OK) result = bsp_audio_poweramp_enable(!mic_test);
    if (result != ESP_OK) {
        bsp_audio_poweramp_enable(false);
        esp_codec_dev_close(codec);
        return result;
    }
    session_rate = rate;
    opened = true;
    capturing = capture;
    ESP_LOGI("bsp_audio", "%s speaker volume: %d%%", bsp_extra_audio_owner_name(session_owner), output_volume);
    return ESP_OK;
}

esp_err_t write_speaker_pcm(const int16_t *pcm, size_t frames, size_t channels,
                            size_t *written, uint32_t timeout_ms, bool track_reference)
{
    int16_t stereo[512];
    const int64_t deadline = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
    size_t offset = 0;
    while (offset < frames) {
        const size_t block_frames = std::min<size_t>(256, frames - offset);
        for (size_t i = 0; i < block_frames; ++i) {
            const auto *input = pcm + (offset + i) * channels;
            const int16_t sample = channels == 2 ? (int32_t(input[0]) + input[1]) / 2 : input[0];
            stereo[i * 2] = stereo[i * 2 + 1] = sample;
        }
        const int64_t remaining = deadline - esp_timer_get_time();
        if (remaining <= 0) return ESP_ERR_TIMEOUT;
        size_t sent = 0;
        const size_t frame_bytes = 2 * sizeof(int16_t);
        const auto ret = bsp_audio_i2s_write(stereo, block_frames * frame_bytes, &sent,
                                             (remaining + 999) / 1000);
        if (track_reference && sent) queue_reference(stereo, sent / frame_bytes);
        if (ret != ESP_OK || sent != block_frames * frame_bytes) return ret == ESP_OK ? ESP_FAIL : ret;
        offset += block_frames;
        if (written) *written = offset * channels * sizeof(int16_t);
    }
    return ESP_OK;
}
}

extern "C" esp_err_t bsp_extra_codec_init(void)
{
    if (control_mutex) return ESP_OK;
    codec = bsp_audio_codec_speaker_init();
    if (!codec) return ESP_FAIL;
    control_mutex = xSemaphoreCreateMutex();
    return control_mutex ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t codec_volume_set(int value)
{
    if (value < 0 || value > MAX_SPEAKER_VOLUME) return ESP_ERR_INVALID_ARG;
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    const int output_volume = session_output_volume(owner.load(), capturing, value);
    const esp_err_t result = opened ? codec_result(esp_codec_dev_set_out_vol(codec, output_volume)) : ESP_OK;
    if (result == ESP_OK) volume.store(static_cast<uint8_t>(value));
    xSemaphoreGive(control_mutex);
    return result;
}

bsp_extra_audio_owner_t bsp_extra_audio_session_get_owner(void) { return owner.load(); }

const char *bsp_extra_audio_owner_name(bsp_extra_audio_owner_t value)
{
    switch (value) {
    case BSP_EXTRA_AUDIO_OWNER_MUSIC: return "Music";
    case BSP_EXTRA_AUDIO_OWNER_RECORDER: return "Recorder";
    case BSP_EXTRA_AUDIO_OWNER_XIAOZHI: return "Xiaozhi";
    case BSP_EXTRA_AUDIO_OWNER_FACTORY_TEST: return "Factory inspection";
    default: return "None";
    }
}

esp_err_t bsp_extra_audio_session_acquire(bsp_extra_audio_owner_t value)
{
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    if (value <= BSP_EXTRA_AUDIO_OWNER_NONE || value >= BSP_EXTRA_AUDIO_OWNER_MAX) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (owner.load() == BSP_EXTRA_AUDIO_OWNER_NONE) {
        owner.store(value);
        result = ESP_OK;
    }
    xSemaphoreGive(control_mutex);
    return result;
}

esp_err_t bsp_extra_audio_session_release(bsp_extra_audio_owner_t value)
{
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    if (value <= BSP_EXTRA_AUDIO_OWNER_NONE || value >= BSP_EXTRA_AUDIO_OWNER_MAX) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (owner.load() == value && !opened) {
        owner.store(BSP_EXTRA_AUDIO_OWNER_NONE);
        result = ESP_OK;
    }
    xSemaphoreGive(control_mutex);
    return result;
}

esp_err_t bsp_audio_voice_open(uint32_t rate, bool capture)
{
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (voice_owner() && !opened) {
        result = open_codecs(rate, capture);
        if (result == ESP_OK) reset_reference(rate);
    }
    xSemaphoreGive(control_mutex);
    if (result == ESP_OK)
        ESP_LOGI("bsp_audio", "ES8311: %lu Hz, PCM16, two I2S slots, capture=%d",
                 static_cast<unsigned long>(rate), capture);
    return result;
}

esp_err_t bsp_audio_voice_read(void *pcm, size_t bytes, size_t *read, uint32_t timeout_ms)
{
    if (read) *read = 0;
    const size_t channels=owner.load()==BSP_EXTRA_AUDIO_OWNER_RECORDER?
                          BSP_AUDIO_VOICE_CHANNELS:BSP_AUDIO_VOICE_RX_CHANNELS;
    if (!pcm || !read || !bytes || bytes%(channels*sizeof(int16_t))) return ESP_ERR_INVALID_ARG;
    if (!voice_owner() || !opened || !capturing) return ESP_ERR_INVALID_STATE;
    return bsp_audio_i2s_read(pcm, bytes, read, timeout_ms);
}

void bsp_audio_voice_reference_read(int16_t *pcm, size_t frames)
{
    portENTER_CRITICAL(&reference_lock);
    for (size_t i = 0; i < frames; ++i) {
        pcm[i] = 0;
        if (reference_delay) {
            --reference_delay;
        } else if (reference_count) {
            pcm[i] = reference[reference_head];
            reference_head = (reference_head + 1) % reference.size();
            --reference_count;
        }
    }
    portEXIT_CRITICAL(&reference_lock);
}

esp_err_t bsp_audio_voice_write(void *pcm, size_t bytes, size_t *written, uint32_t timeout_ms)
{
    if (written) *written = 0;
    const size_t frame_bytes = BSP_AUDIO_VOICE_CHANNELS * sizeof(int16_t);
    if (!pcm || !written || !bytes || bytes%frame_bytes) return ESP_ERR_INVALID_ARG;
    if (!voice_owner() || !opened) return ESP_ERR_INVALID_STATE;
    if (!capturing || owner.load() != BSP_EXTRA_AUDIO_OWNER_XIAOZHI)
        return bsp_audio_i2s_write(pcm, bytes, written, timeout_ms);

    const auto *samples = static_cast<const int16_t *>(pcm);
    const auto deadline = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
    while (*written < bytes) {
        const auto remaining_ms = (deadline - esp_timer_get_time()) / 1000;
        if (remaining_ms <= 0) return ESP_ERR_TIMEOUT;
        size_t count = 0;
        const size_t block = std::min(bytes - *written, size_t(session_rate / 100) * frame_bytes);
        const auto *chunk = samples + *written / sizeof(int16_t);
        const auto ret = bsp_audio_i2s_write(chunk, block, &count, remaining_ms);
        if (count) queue_reference(chunk, count / frame_bytes);
        *written += count;
        if (ret != ESP_OK) return ret;
        if (!count) return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t bsp_audio_voice_write_mono(const int16_t *pcm, size_t frames, uint32_t timeout_ms)
{
    if (!pcm || !frames) return ESP_ERR_INVALID_ARG;
    if (owner.load() != BSP_EXTRA_AUDIO_OWNER_XIAOZHI || !opened) return ESP_ERR_INVALID_STATE;
    return write_speaker_pcm(pcm, frames, 1, nullptr, timeout_ms, capturing);
}

esp_err_t bsp_audio_voice_mute(bool mute)
{
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result=voice_owner() && opened?
                     codec_result(esp_codec_dev_set_out_mute(codec,mute)):ESP_ERR_INVALID_STATE;
    if(result==ESP_OK && owner.load()==BSP_EXTRA_AUDIO_OWNER_RECORDER)
        result=bsp_audio_poweramp_enable(!mute && !capturing);
    xSemaphoreGive(control_mutex);
    return result;
}

esp_err_t bsp_audio_voice_close(void)
{
    if (!control_mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = voice_owner() ? close_codecs() : ESP_ERR_INVALID_STATE;
    xSemaphoreGive(control_mutex);
    return result;
}

bool bsp_extra_audio_acquire(bsp_extra_audio_owner_t value, uint32_t timeout_ms)
{
    if (!control_mutex || (value != BSP_EXTRA_AUDIO_OWNER_MUSIC && value != BSP_EXTRA_AUDIO_OWNER_RECORDER)) return false;
    const int64_t deadline = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
    do {
        xSemaphoreTake(control_mutex, portMAX_DELAY);
        bool available = owner.load() == BSP_EXTRA_AUDIO_OWNER_NONE;
        if (available) {
            owner.store(value);
            app_owner.store(value);
            app_task.store(xTaskGetCurrentTaskHandle());
        }
        xSemaphoreGive(control_mutex);
        if (available) return true;
        if (timeout_ms && esp_timer_get_time() >= deadline) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    } while (true);
}

void bsp_extra_audio_release(void)
{
    if (!control_mutex || app_task.load() != xTaskGetCurrentTaskHandle()) return;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    if (app_owner.load() != BSP_EXTRA_AUDIO_OWNER_NONE && owner.load() == app_owner.load()) {
        close_codecs();
        app_task.store(nullptr);
        app_owner.store(BSP_EXTRA_AUDIO_OWNER_NONE);
        owner.store(BSP_EXTRA_AUDIO_OWNER_NONE);
    }
    xSemaphoreGive(control_mutex);
}

esp_err_t bsp_extra_codec_set_fs(uint32_t rate, uint32_t bits, i2s_slot_mode_t channels)
{
    if (bits != 16 || (channels != I2S_SLOT_MODE_MONO && channels != I2S_SLOT_MODE_STEREO) || rate < 8000 || rate > 48000) return ESP_ERR_INVALID_ARG;
    if (app_task.load() != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = close_codecs();
    if (result == ESP_OK) result = open_codecs(rate, app_owner.load() == BSP_EXTRA_AUDIO_OWNER_RECORDER);
    if (result == ESP_OK) app_channels = channels;
    xSemaphoreGive(control_mutex);
    return result;
}
esp_err_t bsp_extra_codec_dev_stop(void)
{
    if (app_task.load() != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(control_mutex, portMAX_DELAY);
    esp_err_t result = close_codecs();
    xSemaphoreGive(control_mutex);
    return result;
}
esp_err_t bsp_extra_codec_volume_set(int value, int *applied)
{
    const esp_err_t result = codec_volume_set(value);
    if (result == ESP_OK && applied) *applied = volume.load();
    return result;
}
int bsp_extra_codec_volume_get(void) { return volume.load(); }
esp_err_t bsp_extra_audio_drain(void)
{
    if (app_task.load() != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    // More than one complete six-descriptor DMA ring at the lowest supported rate.
    vTaskDelay(pdMS_TO_TICKS(200));
    return ESP_OK;
}
esp_err_t bsp_extra_i2s_write(void *pcm, size_t bytes, size_t *written, uint32_t timeout_ms)
{
    if (written) *written=0;
    const size_t channels=app_channels==I2S_SLOT_MODE_STEREO?2:1;
    if(!pcm || !bytes || bytes%(channels*sizeof(int16_t))) return ESP_ERR_INVALID_ARG;
    if(app_task.load()!=xTaskGetCurrentTaskHandle() || !opened) return ESP_ERR_INVALID_STATE;
    return write_speaker_pcm(static_cast<const int16_t *>(pcm), bytes / (channels * sizeof(int16_t)),
                             channels, written, timeout_ms, false);
}
esp_err_t bsp_extra_i2s_read(void *pcm, size_t bytes, size_t *read, uint32_t timeout_ms)
{
    if (read) *read = 0;
    if (!pcm || !bytes || bytes % sizeof(int16_t)) return ESP_ERR_INVALID_ARG;
    if (app_task.load() != xTaskGetCurrentTaskHandle() || !opened || !capturing) return ESP_ERR_INVALID_STATE;
    if (app_channels == I2S_SLOT_MODE_STEREO) {
        if (bytes % 4) return ESP_ERR_INVALID_ARG;
        size_t count = 0;
        const esp_err_t ret = bsp_audio_i2s_read(pcm, bytes, &count, timeout_ms);
        if (read) *read = count;
        return ret == ESP_OK && count != bytes ? ESP_FAIL : ret;
    }
    int16_t stereo[512];
    auto *mono = static_cast<int16_t *>(pcm);
    const int64_t deadline = esp_timer_get_time() + int64_t(timeout_ms) * 1000;
    size_t offset = 0;
    while (offset < bytes / 2) {
        const size_t frames = std::min<size_t>(256, bytes / 2 - offset);
        size_t received = 0;
        const int64_t remaining = deadline - esp_timer_get_time();
        if (remaining <= 0) return ESP_ERR_TIMEOUT;
        const esp_err_t ret = bsp_audio_i2s_read(stereo, frames * 4, &received, (remaining + 999) / 1000);
        if (ret != ESP_OK || received != frames * 4) return ret == ESP_OK ? ESP_FAIL : ret;
        for (size_t i = 0; i < frames; ++i) mono[offset + i] = stereo[i * 2 + BSP_AUDIO_VOICE_MIC_SLOT];
        offset += frames;
        if (read) *read = offset * 2;
    }
    return ESP_OK;
}
