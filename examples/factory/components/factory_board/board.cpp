#include "factory/board.h"

#include <atomic>
#include <sys/lock.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "esp_wifi.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "pcf85063a.h"

static const char *TAG = "factory_board";
static bsp_init_status_t status;
static SemaphoreHandle_t sensor_mutex;
static pcf85063a_dev_t rtc;
static qmi8658_dev_t imu;
static bool rtc_ready, imu_ready, wifi_ready;
static TaskHandle_t imu_task;
static std::atomic<bool> imu_fast_poll{false};
static portMUX_TYPE imu_snapshot_lock = portMUX_INITIALIZER_UNLOCKED;
static bsp_imu_data_t imu_snapshot;
static int64_t imu_sampled_us = 0;

static void sample_imu(void *)
{
    for (;;) {
        qmi8658_data_t raw{};
        const esp_err_t result = qmi8658_read_sensor_data(&imu, &raw);
        const bsp_imu_data_t sample = {raw.accelX / ONE_G, raw.accelY / ONE_G, raw.accelZ / ONE_G,
                                     raw.gyroX, raw.gyroY, raw.gyroZ, raw.temperature};
        const int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&imu_snapshot_lock);
        imu_snapshot = sample;
        imu_sampled_us = result == ESP_OK ? now : 0;
        portEXIT_CRITICAL(&imu_snapshot_lock);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(imu_fast_poll ? 20 : 200));
    }
}

void bsp_imu_set_game_poll(bool fast)
{
    imu_fast_poll = fast;
    if (imu_task) xTaskNotifyGive(imu_task);
}
static esp_timer_handle_t boot_timer;
static std::atomic<bool> boot_pressed{false};
static std::atomic<uint32_t> boot_count{0};
static _lock_t sd_lock;
static unsigned sd_leases;
static bool sd_mounted;

class SensorLock {
public:
    SensorLock() { xSemaphoreTakeRecursive(sensor_mutex, portMAX_DELAY); }
    ~SensorLock() { xSemaphoreGiveRecursive(sensor_mutex); }
};

const bsp_init_status_t *bsp_get_init_status(void) { return &status; }

static void sample_boot(void *)
{
    static bool candidate;
    static unsigned samples;
    const bool pressed = gpio_get_level(BSP_BUTTON_BOOT) == 0;
    if (candidate != pressed) {
        candidate = pressed;
        samples = 0;
    }
    if (samples < 3 && ++samples == 3 && boot_pressed.exchange(pressed) != pressed && pressed)
        boot_count.fetch_add(1);
}

esp_err_t bsp_user_button_init(void)
{
    if (boot_timer) return ESP_OK;
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BSP_BUTTON_BOOT, .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), TAG, "BOOT GPIO");
    const esp_timer_create_args_t timer = {.callback = sample_boot, .name = "boot_debounce"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer, &boot_timer), TAG, "BOOT timer");
    const esp_err_t ret = esp_timer_start_periodic(boot_timer, 5000);
    if (ret != ESP_OK) {
        esp_timer_delete(boot_timer);
        boot_timer = nullptr;
    }
    return ret;
}

uint32_t bsp_user_button_get_press_count(void) { return boot_count.load(); }

esp_err_t bsp_button_get_pressed(bsp_button_id_t button, bool *pressed)
{
    if (!pressed || button != BSP_BUTTON_ID_BOOT) return ESP_ERR_INVALID_ARG;
    if (!boot_timer) return ESP_ERR_INVALID_STATE;
    *pressed = boot_pressed.load();
    return ESP_OK;
}

static bool valid_datetime(const bsp_sensor_datetime_t &d)
{
    if (d.year < 2000 || d.year > 2099 || d.month < 1 || d.month > 12 ||
        d.day < 1 || d.hour > 23 || d.minute > 59 || d.second > 59) return false;
    const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return d.day <= days[d.month - 1] + (d.month == 2 && d.year % 4 == 0);
}

static int64_t rtc_calendar_seconds(const bsp_sensor_datetime_t &d)
{
    int64_t days = 0;
    for (unsigned year = 2000; year < d.year; ++year) days += year % 4 == 0 ? 366 : 365;
    const uint8_t month_days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (unsigned month = 1; month < d.month; ++month)
        days += month_days[month - 1] + (month == 2 && d.year % 4 == 0);
    return ((days + d.day - 1) * 24 + d.hour) * 3600 + d.minute * 60 + d.second;
}

enum class RtcReadState { Unread, Ready, NotInitialized, TransferFailed, OscillatorStopped, InvalidCalendar };
static RtcReadState rtc_read_state = RtcReadState::Unread;

// Called with SensorLock held. Report a changed failure, rather than logging every poll.
static esp_err_t rtc_read_failed(RtcReadState state, esp_err_t error, const char *reason, const uint8_t *raw = nullptr)
{
    if (rtc_read_state != state) {
        ESP_LOGW(TAG, "RTC read rejected: %s (%s)", reason, esp_err_to_name(error));
        if (raw) ESP_LOGW(TAG, "RTC registers 0x04..0x0A: %02X %02X %02X %02X %02X %02X %02X",
            raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6]);
    }
    rtc_read_state = state;
    return error;
}

esp_err_t bsp_rtc_get_datetime(bsp_sensor_datetime_t *datetime)
{
    if (!datetime) return ESP_ERR_INVALID_ARG;
    SensorLock lock;
    if (!rtc_ready) return rtc_read_failed(RtcReadState::NotInitialized, ESP_ERR_NOT_FOUND, "device not initialized");
    uint8_t raw[7] = {};
    const uint8_t reg = PCF85063A_RTC_SECOND_ADDR;
    esp_err_t ret = i2c_master_transmit_receive(rtc.dev_handle, &reg, 1, raw, sizeof(raw), 100);
    if (ret != ESP_OK) return rtc_read_failed(RtcReadState::TransferFailed, ret, "I2C transaction failed");
    if (raw[0] & 0x80) return rtc_read_failed(RtcReadState::OscillatorStopped,
        ESP_ERR_NOT_FINISHED, "oscillator-stop flag set; calendar is not reliable", raw);
    raw[0] &= 0x7f; raw[1] &= 0x7f; raw[2] &= 0x3f;
    raw[3] &= 0x3f; raw[4] &= 7; raw[5] &= 0x1f;
    for (uint8_t byte : raw) {
        if ((byte & 15) > 9 || (byte >> 4) > 9) return rtc_read_failed(
            RtcReadState::InvalidCalendar, ESP_ERR_NOT_FINISHED, "invalid BCD calendar", raw);
    }
    auto dec = [](uint8_t v) -> uint8_t { return (v >> 4) * 10 + (v & 15); };
    bsp_sensor_datetime_t result = { (uint16_t)(2000 + dec(raw[6])), dec(raw[5]), dec(raw[3]),
                                    dec(raw[2]), dec(raw[1]), dec(raw[0]), dec(raw[4]) };
    if (!valid_datetime(result) || result.weekday > 6) return rtc_read_failed(
        RtcReadState::InvalidCalendar, ESP_ERR_NOT_FINISHED, "calendar fields out of range", raw);
    if (rtc_read_state != RtcReadState::Ready) ESP_LOGI(TAG, "RTC read verified: %04u-%02u-%02u %02u:%02u:%02u",
        result.year, result.month, result.day, result.hour, result.minute, result.second);
    rtc_read_state = RtcReadState::Ready;
    *datetime = result;
    return ESP_OK;
}

esp_err_t bsp_rtc_set_datetime(const bsp_sensor_datetime_t *datetime)
{
    if (!datetime || !valid_datetime(*datetime) || datetime->weekday > 6) return ESP_ERR_INVALID_ARG;
    SensorLock lock;
    if (!rtc_ready) return ESP_ERR_INVALID_STATE;
    auto bcd = [](uint8_t value) -> uint8_t { return ((value / 10) << 4) | (value % 10); };
    // PCF85063 stores the two-digit year; keep the 2000..2099 epoch.
    const uint8_t raw[] = {PCF85063A_RTC_SECOND_ADDR, bcd(datetime->second), bcd(datetime->minute),
        bcd(datetime->hour), bcd(datetime->day), bcd(datetime->weekday),
        bcd(datetime->month), bcd(datetime->year - 2000)};
    esp_err_t ret = i2c_master_transmit(rtc.dev_handle, raw, sizeof(raw), 100);
    if (ret != ESP_OK) return rtc_read_failed(RtcReadState::TransferFailed, ret, "I2C calendar write failed");
    // A successful I2C write alone does not prove the oscillator/calendar is valid.
    bsp_sensor_datetime_t verified = {};
    ret = bsp_rtc_get_datetime(&verified);
    if (ret != ESP_OK) return ret;
    const int64_t elapsed = rtc_calendar_seconds(verified) - rtc_calendar_seconds(*datetime);
    // Allow the second to tick, including across a day/month/year boundary.
    if (elapsed < 0 || elapsed > 1 || (elapsed == 0 && verified.weekday != datetime->weekday)) {
        ESP_LOGW(TAG, "RTC calendar readback differs from the requested time");
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t bsp_rtc_init(void)
{
    ESP_RETURN_ON_ERROR(bsp_i2c_init(), TAG, "I2C");
    SensorLock lock;
    if (!rtc_ready) {
        esp_err_t ret = ESP_FAIL;
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            ret = pcf85063a_init(&rtc, bsp_i2c_get_handle(), BSP_RTC_I2C_ADDRESS);
            if (ret == ESP_OK) break;
            if (rtc.dev_handle) i2c_master_bus_rm_device(rtc.dev_handle);
            rtc = {};
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "PCF85063 init failed at 0x%02X: %s", BSP_RTC_I2C_ADDRESS, esp_err_to_name(ret));
            return ESP_ERR_NOT_FOUND;
        }
        rtc_ready = true;
    }

    bsp_sensor_datetime_t date = {};
    if (bsp_rtc_get_datetime(&date) == ESP_ERR_NOT_FINISHED) {
        // The chip requires a complete calendar. 2000-01-01 was a Saturday.
        const bsp_sensor_datetime_t fallback = {2000, 1, 1, 12, 0, 0, 6};
        esp_err_t ret = ESP_FAIL;
        // After power-up without a coin cell, OS may remain set until the crystal stabilizes.
        for (unsigned attempt = 0; attempt <= 20; ++attempt) {
            ret = bsp_rtc_set_datetime(&fallback);
            if (ret == ESP_OK || rtc_read_state != RtcReadState::OscillatorStopped || attempt == 20) break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "RTC initialized to default Beijing time 2000-01-01 12:00:00");
        } else {
            ESP_LOGW(TAG, "RTC default time write failed: %s", esp_err_to_name(ret));
        }
    }
    return ESP_OK;
}

esp_err_t bsp_imu_init(void)
{
    if (imu_ready) return ESP_OK;
    ESP_RETURN_ON_ERROR(bsp_i2c_init(), TAG, "I2C");
    SensorLock lock;
    auto configure = [&]() -> esp_err_t {
        ESP_RETURN_ON_ERROR(i2c_master_probe(bsp_i2c_get_handle(), BSP_IMU_I2C_ADDRESS, 100), TAG, "IMU probe");
        ESP_RETURN_ON_ERROR(qmi8658_init(&imu, bsp_i2c_get_handle(), QMI8658_ADDRESS_HIGH), TAG, "QMI8658");
        // Preserve the original gravity game's scale, sampling rate and SI units.
        ESP_RETURN_ON_ERROR(qmi8658_set_accel_range(&imu, QMI8658_ACCEL_RANGE_8G), TAG, "IMU range");
        ESP_RETURN_ON_ERROR(qmi8658_set_accel_odr(&imu, QMI8658_ACCEL_ODR_500HZ), TAG, "IMU rate");
        qmi8658_set_accel_unit_mps2(&imu, true);
        return qmi8658_write_register(&imu, QMI8658_CTRL5, 0x03);
    };
    esp_err_t ret = configure();
    if (ret == ESP_OK && xTaskCreate(sample_imu, "imu_sample", 3072, nullptr, 2, &imu_task) != pdPASS)
        ret = ESP_ERR_NO_MEM;
    if (ret == ESP_OK) imu_ready = true;
    else {
        if (imu.dev_handle) i2c_master_bus_rm_device(imu.dev_handle);
        imu = {};
    }
    return ret;
}

esp_err_t bsp_imu_get_data(bsp_imu_data_t *data)
{
    if (!data) return ESP_ERR_INVALID_ARG;
    if (!imu_ready) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&imu_snapshot_lock);
    const auto stamp = imu_sampled_us;
    const auto sample = imu_snapshot;
    portEXIT_CRITICAL(&imu_snapshot_lock);
    if (!stamp || esp_timer_get_time() - stamp > 600000) return ESP_ERR_NOT_FINISHED;
    *data = sample;
    return ESP_OK;
}

esp_err_t bsp_battery_get_data(bsp_battery_data_t *data)
{
    if (!data) return ESP_ERR_INVALID_ARG;
    SensorLock lock;
    bsp_bat_info_t raw{};
    ESP_RETURN_ON_ERROR(bsp_get_bat_info(&raw), TAG, "AXP2101 sample");
    *data = {
        .present = raw.battery_exist, .soc_valid = raw.battery_exist && raw.soc_percent <= 100,
        .charging = raw.charging, .discharging = raw.discharging,
        .usb_present = raw.vbus_present, .usb_good = raw.vbus_good,
        .voltage_mv = raw.vbat_mv, .percent = raw.soc_percent,
    };
    return ESP_OK;
}

static esp_err_t mount_sd_locked()
{
    if (sd_mounted) return ESP_OK;
    const esp_err_t ret = bsp_sdcard_init(BSP_SD_MOUNT_POINT);
    sd_mounted = ret == ESP_OK;
    return ret;
}

esp_err_t bsp_sdcard_mount(void)
{
    _lock_acquire(&sd_lock);
    const esp_err_t ret = mount_sd_locked();
    _lock_release(&sd_lock);
    return ret;
}

esp_err_t bsp_sdcard_acquire(void)
{
    _lock_acquire(&sd_lock);
    const esp_err_t ret = mount_sd_locked();
    if (ret == ESP_OK) ++sd_leases;
    _lock_release(&sd_lock);
    return ret;
}

void bsp_sdcard_release(void)
{
    _lock_acquire(&sd_lock);
    if (sd_leases) --sd_leases;
    _lock_release(&sd_lock);
}

esp_err_t bsp_sdcard_unmount(void)
{
    _lock_acquire(&sd_lock);
    esp_err_t ret = ESP_ERR_INVALID_STATE;
    if (sd_leases == 0) {
        ret = bsp_sdcard_deinit(BSP_SD_MOUNT_POINT);
        if (ret == ESP_OK) sd_mounted = false;
    }
    _lock_release(&sd_lock);
    return ret;
}

esp_err_t bsp_sdcard_get_info(bsp_sdcard_info_t *info)
{
    if (!info) return ESP_ERR_INVALID_ARG;
    _lock_acquire(&sd_lock);
    bsp_sdcard_info_t sample{};
    sample.mounted = sd_mounted;
    esp_err_t ret = ESP_OK;
    if (sd_mounted) {
        ret = esp_vfs_fat_info(BSP_SD_MOUNT_POINT, &sample.total_bytes, &sample.free_bytes);
        sample.capacity_bytes = sample.total_bytes;
    }
    *info = sample;
    _lock_release(&sd_lock);
    return ret;
}

esp_err_t bsp_wifi_init(void)
{
    if (wifi_ready) return ESP_OK;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "Netif");
    esp_err_t ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) return ret;
    static esp_netif_t *sta, *ap;
    if (!sta) sta = esp_netif_create_default_wifi_sta();
    if (!ap) ap = esp_netif_create_default_wifi_ap();
    if (!sta || !ap) return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "Wi-Fi driver");
    ret = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (ret == ESP_OK) ret = esp_wifi_set_mode(WIFI_MODE_STA);
    if (ret != ESP_OK) { esp_wifi_deinit(); return ret; }
    // Connection credentials, scanning and provisioning belong to network_service.
    wifi_ready = true;
    return ESP_OK;
}

static void report(const char *name, esp_err_t result)
{
    if (result == ESP_OK) ESP_LOGI(TAG, "%s ready", name);
    else ESP_LOGW(TAG, "%s unavailable: %s", name, esp_err_to_name(result));
}

esp_err_t bsp_wifi_start(void)
{
    if (!wifi_ready) return ESP_ERR_INVALID_STATE;
    // esp_wifi_start is idempotent when the initialized Wi-Fi driver is running.
    return esp_wifi_start();
}

esp_err_t bsp_init(void)
{
    const esp_err_t nvs = nvs_flash_init();
    report("NVS", nvs);
    status.i2c = bsp_board_init();
    ESP_RETURN_ON_ERROR(status.i2c, TAG, "Board I2C/EXIO");
    status.display = bsp_factory_display_start(&status.touch);
    ESP_RETURN_ON_ERROR(status.display, TAG, "Display");
    report("Touch", status.touch);

    sensor_mutex = xSemaphoreCreateRecursiveMutex();
    if (!sensor_mutex) return ESP_ERR_NO_MEM;
    status.button = bsp_user_button_init(); report("BOOT", status.button);
    status.audio = bsp_audio_codec_speaker_init() ? bsp_audio_poweramp_enable(false) : ESP_FAIL;
    report("ES8311", status.audio);
    status.battery = bsp_bat_init(); report("AXP2101", status.battery);
    status.rtc = bsp_rtc_init(); report("PCF85063", status.rtc);
    if (status.rtc == ESP_OK) {
        bsp_sensor_datetime_t date{};
        report("RTC calendar", bsp_rtc_get_datetime(&date));
    }
    status.imu = bsp_imu_init(); report("QMI8658", status.imu);
    status.sdcard = bsp_sdcard_mount(); report("microSD", status.sdcard);
    status.wifi = nvs == ESP_OK ? bsp_wifi_init() : nvs;
    report("Wi-Fi", status.wifi);
    return ESP_OK;
}
