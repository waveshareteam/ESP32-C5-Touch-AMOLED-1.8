#include "Audio_Test.h"
#include <stdint.h>
#include <stdlib.h>
#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RATE 24000
#define BLOCK 240
#define FRAMES (2 * RATE)
#define VOLUME 100
#define MIC_GAIN_DB 18.0f

static const char *TAG = "Audio_Test";
static int16_t pcm[2 * BLOCK];

static bool cycle(esp_codec_dev_handle_t codec, int16_t *recording)
{
    vTaskDelay(pdMS_TO_TICKS(250));
    // Discard stale input collected while the speaker was playing.
    for (int i = 0; i < 20; ++i) {
        if (esp_codec_dev_read(codec, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK) return false;
    }
    ESP_LOGI(TAG, "REC 2s");
    int peak = 0, clipped = 0, sum = 0;
    for (int pos = 0; pos < FRAMES; pos += BLOCK) {
        if (esp_codec_dev_read(codec, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK) return false;
        for (int i = 0; i < BLOCK; ++i) {
            // Left slot is the microphone. Right slot is the DAC reference.
            int sample = pcm[2 * i];
            recording[pos + i] = sample;
            int mag = abs(sample);
            if (mag > peak) peak = mag;
            if (mag >= 32760) ++clipped;
            sum += mag;
        }
    }
    ESP_LOGI(TAG, "PLAY 2s peak=%d mean_abs=%d clipped=%d", peak, sum / FRAMES, clipped);
    if (esp_codec_dev_set_out_mute(codec, false) != ESP_CODEC_DEV_OK ||
        bsp_audio_poweramp_enable(true) != ESP_OK) return false;
    vTaskDelay(pdMS_TO_TICKS(30));
    for (int pos = 0; pos < FRAMES; pos += BLOCK) {
        for (int i = 0; i < BLOCK; ++i) {
            pcm[2 * i] = pcm[2 * i + 1] = recording[pos + i];
        }
        if (esp_codec_dev_write(codec, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK) return false;
    }
    vTaskDelay(pdMS_TO_TICKS(120));
    return bsp_audio_poweramp_enable(false) == ESP_OK &&
           esp_codec_dev_set_out_mute(codec, true) == ESP_CODEC_DEV_OK;
}

void audio_test_run(void)
{
    ESP_ERROR_CHECK(bsp_board_init());
    ESP_ERROR_CHECK(bsp_audio_poweramp_enable(false));
    esp_codec_dev_handle_t codec = bsp_audio_codec_microphone_init();
    if (!codec) {
        ESP_LOGE(TAG, "ES8311 init failed");
        return;
    }
    int16_t *recording = heap_caps_malloc(FRAMES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recording) {
        ESP_LOGE(TAG, "Cannot allocate 96000 bytes in PSRAM");
        return;
    }
    esp_codec_dev_sample_info_t fmt = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
    if (esp_codec_dev_open(codec, &fmt) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_set_out_vol(codec, VOLUME) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_set_in_gain(codec, MIC_GAIN_DB) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_write(codec, pcm, sizeof(pcm)) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_set_out_mute(codec, true) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "ES8311 configuration failed");
    } else {
        ESP_LOGI(TAG, "24 kHz PCM16, volume=%d, mic gain=%.1f dB", VOLUME, MIC_GAIN_DB);
        while (cycle(codec, recording)) {}
        ESP_LOGE(TAG, "Recording or playback failed");
    }
    if (bsp_audio_poweramp_enable(false) != ESP_OK) ESP_LOGE(TAG, "PA shutdown failed");
    esp_codec_dev_set_out_mute(codec, true);
    esp_codec_dev_close(codec);
    free(recording);
}
