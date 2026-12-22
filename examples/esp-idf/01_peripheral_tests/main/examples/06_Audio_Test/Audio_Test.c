#include "Audio_Test.h"

#include <stdint.h>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define AUDIO_TEST_SAMPLE_RATE     24000
#define AUDIO_TEST_FRAME_SAMPLES   240  /* 10 ms, mono PCM16 */
#define AUDIO_TEST_VOLUME          90   /* 0..100 */
#define AUDIO_TEST_MIC_GAIN_DB     18.0f

static const char *TAG = "Audio_Test";

void audio_test_run(void)
{
    /* Both BSP entry points return the same full-duplex ES8311 device.
     * Open it once so RX and TX use identical clocks and sample formats. */
    esp_codec_dev_handle_t codec = bsp_audio_codec_microphone_init();
    if (codec == NULL) {
        ESP_LOGE(TAG, "ES8311 initialization failed; check I2C and board power");
        (void)bsp_audio_poweramp_enable(false);
        return;
    }

    int ret = bsp_audio_poweramp_enable(false);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot disable power amplifier: %d", ret);
        return;
    }
    esp_codec_dev_sample_info_t format = {
        .sample_rate = AUDIO_TEST_SAMPLE_RATE,
        .channel = 1,
        .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), /* ES8311 ADC is left; right is DAC reference. */
        .bits_per_sample = 16,
    };
    ret = esp_codec_dev_open(codec, &format);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Cannot open codec: %d", ret);
        goto cleanup;
    }
    ret = esp_codec_dev_set_out_vol(codec, AUDIO_TEST_VOLUME);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Cannot set speaker volume: %d", ret);
        goto cleanup;
    }
    ret = esp_codec_dev_set_in_gain(codec, AUDIO_TEST_MIC_GAIN_DB);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Cannot set microphone gain: %d", ret);
        goto cleanup;
    }

    int16_t pcm[AUDIO_TEST_FRAME_SAMPLES] = {0};
    ret = esp_codec_dev_write(codec, pcm, sizeof(pcm));
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Cannot prime speaker with silence: %d", ret);
        goto cleanup;
    }
    ret = bsp_audio_poweramp_enable(true);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Cannot enable power amplifier: %d", ret);
        goto cleanup;
    }

    ESP_LOGI(TAG, "Loopback: 24000 Hz, mono PCM16; DIN=23 DOUT=26 BCLK=25 WS=24, no MCLK");
    ESP_LOGI(TAG, "Volume=%d, mic gain=%.1f dB; keep speaker away from mic to avoid feedback",
             AUDIO_TEST_VOLUME, (double)AUDIO_TEST_MIC_GAIN_DB);

    TickType_t last_log = xTaskGetTickCount();
    uint32_t peak = 0, clipped = 0;
    uint64_t magnitude_sum = 0;
    uint32_t sample_count = 0;
    while (true) {
        ret = esp_codec_dev_read(codec, pcm, sizeof(pcm));
        if (ret != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "Microphone read failed: %d", ret);
            break;
        }
        for (size_t i = 0; i < AUDIO_TEST_FRAME_SAMPLES; ++i) {
            int32_t sample = pcm[i];
            uint32_t magnitude = sample < 0 ? -sample : sample;
            if (magnitude > peak) peak = magnitude;
            magnitude_sum += magnitude;
            if (magnitude >= 32760) ++clipped;
        }
        sample_count += AUDIO_TEST_FRAME_SAMPLES;
        ret = esp_codec_dev_write(codec, pcm, sizeof(pcm));
        if (ret != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "Speaker write failed: %d", ret);
            break;
        }
        TickType_t now = xTaskGetTickCount();
        if ((now - last_log) >= pdMS_TO_TICKS(1000)) {
            ESP_LOGI(TAG, "Mic peak=%lu/32768, mean_abs=%lu, clipped=%lu",
                     (unsigned long)peak, (unsigned long)(magnitude_sum / sample_count),
                     (unsigned long)clipped);
            peak = clipped = sample_count = 0;
            magnitude_sum = 0;
            last_log = now;
        }
    }

cleanup:
    /* Silence the PA even after a read/write failure. BSP owns the handle. */
    if (bsp_audio_poweramp_enable(false) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to disable power amplifier");
    }
    if (esp_codec_dev_close(codec) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Failed to close codec");
    }
}
