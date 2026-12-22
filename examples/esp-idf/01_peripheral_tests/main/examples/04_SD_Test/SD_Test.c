#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"

static const char *TAG = "SD_Test";

void sd_device_run(void)
{
    ESP_ERROR_CHECK(bsp_board_init());
    ESP_ERROR_CHECK(bsp_i2c_init());

    esp_err_t ret = bsp_sdcard_init("/sdcard");
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD card mount failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "SD card mounted successfully at /sdcard");

    while (true) {
        FILE *f = fopen("/sdcard/test.txt", "r");
        if (f != NULL) {
            char buf[128];
            size_t n = fread(buf, 1, sizeof(buf) - 1, f);
            buf[n] = '\0';
            ESP_LOGI(TAG, "Read from SD: %s", buf);
            fclose(f);
        } else {
            ESP_LOGW(TAG, "No test.txt on SD card, creating one");
            f = fopen("/sdcard/test.txt", "w");
            if (f != NULL) {
                fprintf(f, "SD card write test OK");
                fclose(f);
                ESP_LOGI(TAG, "Write test OK");
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
