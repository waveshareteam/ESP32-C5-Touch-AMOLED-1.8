#include "Bat_Test.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"

#define BAT_TEST_DELAY_MS     (2000)

static const char *TAG = "bat_test";

void bat_test_run(void)
{
    bsp_bat_info_t bat_info = {0};
    esp_err_t ret = ESP_OK;
    const char *state_str = "Unknown";

    ESP_ERROR_CHECK(bsp_bat_init());

    while (true) {
        ret = bsp_get_bat_info(&bat_info);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "battery info read failed: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(BAT_TEST_DELAY_MS));
            continue;
        }

        if (bat_info.charging) {
            state_str = "Charging";
        } else if (bat_info.discharging) {
            state_str = "Discharging";
        } else {
            state_str = "Idle";
        }

        ESP_LOGI(TAG, "State: %s", state_str);
        ESP_LOGI(TAG, "VBUS:  %s, %s, %u mV",
                 bat_info.vbus_present ? "present" : "absent",
                 bat_info.vbus_good ? "good" : "bad",
                 bat_info.vbus_mv);
        if (bat_info.battery_exist) {
            ESP_LOGI(TAG, "VBAT:  %u mV, %u %%", bat_info.vbat_mv, bat_info.soc_percent);
        }
        ESP_LOGI(TAG, "VSYS: %u mV", bat_info.vsys_mv);
        ESP_LOGI(TAG, "Temp:  %d °C", bat_info.temp_c);
        ESP_LOGI(TAG, "Battery: %s", bat_info.battery_exist ? "present" : "absent");
        ESP_LOGI(TAG, "------------------------------");

        vTaskDelay(pdMS_TO_TICKS(BAT_TEST_DELAY_MS));
    }
}
