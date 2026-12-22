#include "examples/01_Display_Test/Display_Test.h"
#include "examples/02_IMU_Test/IMU_Test.h"
#include "examples/03_RTC_Test/RTC_Test.h"
#include "examples/04_SD_Test/SD_Test.h"
#include "examples/05_Bat_Test/Bat_Test.h"
#include "examples/06_Audio_Test/Audio_Test.h"
#include "bsp/esp-bsp.h"
#include "esp_board_manager.h"

// Only one example code can be run at a time
#define EXAMPLE_DISPLAY_TEST    0
#define EXAMPLE_IMU_TEST        0
#define EXAMPLE_RTC_TEST        0
#define EXAMPLE_SD_TEST         0
#define EXAMPLE_BAT_TEST        0
#define EXAMPLE_AUDIO_TEST      1

#if (EXAMPLE_DISPLAY_TEST + EXAMPLE_IMU_TEST + EXAMPLE_RTC_TEST + EXAMPLE_SD_TEST + EXAMPLE_BAT_TEST + EXAMPLE_AUDIO_TEST) != 1
#error "Select exactly one example"
#endif

void app_main(void)
{
    void *i2c_bus = NULL;
    ESP_ERROR_CHECK(esp_board_manager_init());
    ESP_ERROR_CHECK(esp_board_manager_get_periph_handle("i2c_master", &i2c_bus));
    ESP_ERROR_CHECK(bsp_i2c_set_handle(i2c_bus));

#if EXAMPLE_DISPLAY_TEST
    display_colorbar_run();
#elif EXAMPLE_IMU_TEST
    imu_device_run();
#elif EXAMPLE_RTC_TEST
    rtc_device_run();
#elif EXAMPLE_SD_TEST
    sd_device_run();
#elif EXAMPLE_BAT_TEST
    bat_test_run();
#elif EXAMPLE_AUDIO_TEST
    audio_test_run();
#endif
}
