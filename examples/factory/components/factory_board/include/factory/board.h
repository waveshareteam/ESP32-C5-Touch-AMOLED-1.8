#pragma once
#include "bsp/esp-bsp.h"
#include "lvgl.h"
#include "qmi8658.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    esp_err_t i2c, display, touch;
    esp_err_t button, audio, rtc, imu, sdcard, wifi, battery;
} bsp_init_status_t;

/* Call once from app_main before starting APPs. Required display errors are
 * returned; optional peripheral failures are logged and stored in status. */
esp_err_t bsp_init(void);
const bsp_init_status_t *bsp_get_init_status(void);

lv_display_t *bsp_display_get(void);
lv_indev_t *bsp_display_get_input_dev(void);
esp_err_t bsp_factory_display_start(esp_err_t *touch_status);
bool bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);
esp_err_t bsp_display_show(void);
esp_err_t bsp_display_brightness_set(int value);
int bsp_display_brightness_get(void);

#define BSP_SD_MOUNT_POINT "/sdcard"
#define BSP_BUTTON_BOOT GPIO_NUM_28
esp_err_t bsp_user_button_init(void);
uint32_t bsp_user_button_get_press_count(void);

typedef enum {
    BSP_BUTTON_ID_BOOT,
} bsp_button_id_t;
/* Normalized physical state: BOOT GPIO28 is active-low. */
esp_err_t bsp_button_get_pressed(bsp_button_id_t button, bool *pressed);

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second, weekday;
} bsp_sensor_datetime_t;

typedef struct {
    float accel_x, accel_y, accel_z; /* g */
    float gyro_x, gyro_y, gyro_z;    /* degrees/second */
    float temperature_c;
} bsp_imu_data_t;
esp_err_t bsp_rtc_init(void);
// ESP_ERR_NOT_FINISHED means the chip responded but its time is invalid.
esp_err_t bsp_rtc_get_datetime(bsp_sensor_datetime_t *datetime);
esp_err_t bsp_rtc_set_datetime(const bsp_sensor_datetime_t *datetime);
esp_err_t bsp_imu_init(void);
esp_err_t bsp_imu_get_data(bsp_imu_data_t *data);
void bsp_imu_set_game_poll(bool fast);

typedef struct {
    bool present, soc_valid, charging, discharging, usb_present, usb_good;
    uint16_t voltage_mv, percent;
} bsp_battery_data_t;
esp_err_t bsp_battery_get_data(bsp_battery_data_t *data);

typedef struct {
    bool mounted;
    uint64_t capacity_bytes, total_bytes, free_bytes;
} bsp_sdcard_info_t;
esp_err_t bsp_sdcard_mount(void);
/* Active APPs acquire/release a lease so Settings cannot unmount an in-use card. */
esp_err_t bsp_sdcard_acquire(void);
void bsp_sdcard_release(void);
esp_err_t bsp_sdcard_unmount(void);
esp_err_t bsp_sdcard_get_info(bsp_sdcard_info_t *info);

/* Driver/netif initialization only. Credentials/scan/provisioning belong to APPs. */
esp_err_t bsp_wifi_init(void);
/* Start the initialized radio for scanning/provisioning. Does not connect. */
esp_err_t bsp_wifi_start(void);

#ifdef __cplusplus
}
#endif
