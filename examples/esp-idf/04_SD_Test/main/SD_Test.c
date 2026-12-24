#include <fcntl.h>
#include <unistd.h>
#include "SD_Test.h"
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

    const char *path = "/sdcard/SDTEST.TMP";
    const char payload[] = "ESP32-C5 SD write/read test";
    char data[sizeof(payload)] = {0};
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0666);
    if (fd < 0) {
        ESP_LOGE(TAG, "Cannot create SDTEST.TMP, check existing file and card permissions");
    } else {
        bool ok = write(fd, payload, sizeof(payload) - 1) == sizeof(payload) - 1;
        if (close(fd) != 0) ok = false;
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t n = fread(data, 1, sizeof(data), f);
            ok = ok && !ferror(f) && n == sizeof(payload) - 1 && !memcmp(data, payload, n);
            if (fclose(f) != 0) ok = false;
        } else ok = false;
        if (ok) ESP_LOGI(TAG, "SD write/read verified");
        else ESP_LOGE(TAG, "SD write/read FAILED");
        if (remove(path) != 0) ESP_LOGW(TAG, "Cannot remove SDTEST.TMP");
    }
    ret = bsp_sdcard_deinit("/sdcard");
    if (ret != ESP_OK) ESP_LOGE(TAG, "Unmount failed: %s", esp_err_to_name(ret));
}
