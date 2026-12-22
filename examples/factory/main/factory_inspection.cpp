#include "factory_inspection.hpp"
#include "factory_ble_scan.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include "bsp_board_extra.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

namespace {
constexpr char TAG[] = "factory_inspection";
constexpr char NVS_NAMESPACE[] = "factory_test";
constexpr char NVS_KEY[] = "completed";
constexpr uint32_t BACKGROUND = 0x111923;
constexpr uint32_t TEXT = 0xf0f5fa;
constexpr uint32_t MUTED = 0xaebfd1;
constexpr int WIDTH = BSP_LCD_H_RES;
constexpr int HEIGHT = BSP_LCD_V_RES;
constexpr int COLUMNS = 8, ROWS = 8;
constexpr unsigned WIFI_TO_BLE_DELAY_MS = 1000;

enum Action : uint32_t { Done = 1, Retry, Desktop, Boot };
enum class TestStatus { Failed, Passed, NoAccessPoints, NoDevices };
struct StatusStyle {
    const char *text;
    uint32_t color;
};
constexpr StatusStyle STATUS_STYLES[] = {
    {"FAIL", 0xff9189}, {"PASS", 0x63dda6}, {"NO AP", 0xffcd73}, {"NO DEVICE", 0xffcd73}
};

struct Result {
    const char *name;
    TestStatus status = TestStatus::Failed;
    char detail[48]{};

    const StatusStyle &style() const { return STATUS_STYLES[static_cast<unsigned>(status)]; }

    void set(bool ok, const char *reason)
    {
        status = ok ? TestStatus::Passed : TestStatus::Failed;
        snprintf(detail, sizeof(detail), "%s", reason);
    }
    void set(esp_err_t error, const char *success)
    {
        set(error == ESP_OK, error == ESP_OK ? success : esp_err_to_name(error));
    }
};

lv_obj_t *screen;
lv_obj_t *tiles[ROWS][COLUMNS];
TaskHandle_t startup_task;
uint32_t boot_presses;

bool inspection_completed()
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return false;
    uint8_t completed = 0;
    const auto error = nvs_get_u8(handle, NVS_KEY, &completed);
    nvs_close(handle);
    return error == ESP_OK && completed == 1;
}

esp_err_t save_completion()
{
    nvs_handle_t handle;
    auto error = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (error != ESP_OK) return error;
    error = nvs_set_u8(handle, NVS_KEY, 1);
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    return error;
}

lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y,
                const lv_font_t *font, uint32_t color = TEXT)
{
    auto *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    return obj;
}

void button(const char *text, int x, int y, int width, Action action)
{
    auto *obj = lv_button_create(screen);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, 52);
    lv_obj_set_ext_click_area(obj, 5);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x17518b), 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x2976be), LV_STATE_PRESSED);
    lv_obj_set_style_radius(obj, 8, 0);
    lv_obj_add_event_cb(obj, [](lv_event_t *event) {
        const auto value = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
        xTaskNotify(startup_task, value, eSetValueWithoutOverwrite);
    }, LV_EVENT_PRESSED, reinterpret_cast<void *>(action));
    auto *caption = label(obj, text, 0, 0, &lv_font_montserrat_18);
    lv_obj_remove_flag(caption, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(caption);
}

// Called with the display locked, before exposing the new page's controls.
void reset_page()
{
    lv_obj_clean(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(BACKGROUND), 0);
    xTaskNotifyStateClear(nullptr);
    boot_presses = bsp_user_button_get_press_count();
}

Action wait_for_action()
{
    uint32_t action;
    do {
        if (xTaskNotifyWait(0, 0, &action, pdMS_TO_TICKS(100)) == pdTRUE) {
            return static_cast<Action>(action);
        }
    } while (bsp_user_button_get_press_count() == boot_presses);
    return Boot;
}

void show_colors()
{
    constexpr uint32_t colors[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff, 0x000000};
    for (auto color : colors) {
        bsp_display_lock(0);
        if (color == colors[0]) reset_page();
        lv_obj_set_style_bg_color(screen, lv_color_hex(color), 0);
        bsp_display_unlock();
        vTaskDelay(pdMS_TO_TICKS(1200));
    }
}

void touch_event(lv_event_t *)
{
    auto *input = lv_indev_active();
    if (!input) return;
    lv_point_t point{};
    lv_indev_get_point(input, &point);
    if (point.x < 0 || point.x >= WIDTH || point.y < 0 || point.y >= HEIGHT) return;
    auto *tile = tiles[point.y * ROWS / HEIGHT][point.x * COLUMNS / WIDTH];
    lv_obj_set_style_bg_color(tile, lv_color_hex(0x35c88e), 0);
}

bool run_touch_page()
{
    bsp_display_lock(0);
    reset_page();

    auto *grid = lv_obj_create(screen);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, WIDTH, HEIGHT);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(grid, touch_event, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(grid, touch_event, LV_EVENT_PRESSING, nullptr);
    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLUMNS; ++col) {
            const int x = col * WIDTH / COLUMNS;
            const int y = row * HEIGHT / ROWS;
            auto *tile = tiles[row][col] = lv_obj_create(grid);
            lv_obj_remove_style_all(tile);
            lv_obj_remove_flag(tile, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_pos(tile, x, y);
            lv_obj_set_size(tile, (col + 1) * WIDTH / COLUMNS - x - 1,
                            (row + 1) * HEIGHT / ROWS - y - 1);
            lv_obj_set_style_bg_color(tile, lv_color_hex(0x293b4c), 0);
            lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        }
    }
    for (auto *hint : {
             label(screen, "Touch test", 16, 12, &lv_font_montserrat_24),
             label(screen, "Trace the edges and sweep across the grid.", 16, 48, &lv_font_montserrat_14),
             label(screen, "BOOT skips this step", 16, 423, &lv_font_montserrat_14)}) {
        lv_obj_set_style_bg_color(hint, lv_color_hex(BACKGROUND), 0);
        lv_obj_set_style_bg_opa(hint, LV_OPA_COVER, 0);
    }
    button("Done", (WIDTH - 216) / 2, 359, 216, Done);
    bsp_display_unlock();
    return wait_for_action() == Done;
}

void show_status(const char *title, const char *instruction)
{
    bsp_display_lock(0);
    reset_page();
    label(screen, title, 16, 24, &lv_font_montserrat_24);
    auto *instructions = label(screen, instruction, 16, 67, &lv_font_montserrat_16, MUTED);
    lv_obj_set_width(instructions, WIDTH - 32);
    bsp_display_unlock();
}

esp_err_t read_sd_root()
{
    const auto error = bsp_sdcard_acquire();
    if (error != ESP_OK) return error;

    auto *dir = opendir(BSP_SD_MOUNT_POINT);
    bool readable = false;
    if (dir) {
        errno = 0;
        // EOF without an error is valid for a freshly formatted, empty card.
        readable = readdir(dir) != nullptr || errno == 0;
        readable = closedir(dir) == 0 && readable;
    }
    bsp_sdcard_release();
    return readable ? ESP_OK : ESP_FAIL;
}

void check_peripherals(Result &battery, Result &sd, Result &imu, Result &pmu, Result &rtc)
{
    auto error = bsp_bat_init(); // Initialization validates the AXP2101 chip ID.
    bsp_battery_data_t data{};
    if (error == ESP_OK) error = bsp_battery_get_data(&data);
    pmu.set(error, "Chip ID and registers read");
    if (pmu.status != TestStatus::Passed) battery.set(false, "Battery data unavailable");
    else if (!data.present) battery.set(false, "No battery connected");
    else if (!data.voltage_mv || !data.soc_valid) battery.set(false, "Invalid voltage or charge level");
    else {
        battery.status = TestStatus::Passed;
        snprintf(battery.detail, sizeof(battery.detail), "%u mV, %u%%", data.voltage_mv, data.percent);
    }

    sd.set(read_sd_root(), "Root directory read");

    error = bsp_imu_init(); // Initialization validates WHO_AM_I and starts sampling.
    if (error == ESP_OK) {
        bsp_imu_data_t sample{};
        for (int attempt = 0; attempt < 4; ++attempt) {
            error = bsp_imu_get_data(&sample);
            if (error == ESP_OK) {
                const float magnitude = std::hypot(sample.accel_x, sample.accel_y, sample.accel_z);
                if (!std::isfinite(magnitude) || magnitude == 0 ||
                    !std::isfinite(sample.gyro_x) || !std::isfinite(sample.gyro_y) ||
                    !std::isfinite(sample.gyro_z)) error = ESP_ERR_INVALID_RESPONSE;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    imu.set(error, "Accel and gyro samples read");

    bsp_sensor_datetime_t before{}, after{};
    error = bsp_rtc_init();
    if (error == ESP_OK) error = bsp_rtc_get_datetime(&before);
    if (error == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(1200));
        error = bsp_rtc_get_datetime(&after);
    }
    rtc.set(error, "Calendar read");
    if (error == ESP_OK) {
        const auto seconds = (60 + after.second - before.second) % 60;
        const bool advancing = seconds == 1 || seconds == 2;
        rtc.set(advancing, advancing ? "Clock advancing" : "Unexpected clock progression");
    }
}

esp_err_t run_audio_tone_test()
{
    constexpr auto owner = BSP_EXTRA_AUDIO_OWNER_FACTORY_TEST;
    const auto acquired = bsp_extra_audio_session_acquire(owner);
    if (acquired != ESP_OK) return acquired;

    constexpr size_t RATE = 16000;
    constexpr size_t FRAMES = 160;
    constexpr size_t CHANNELS = BSP_AUDIO_VOICE_CHANNELS;
    // One 1 kHz sine period at 16 kHz. Each block contains ten whole periods.
    constexpr int16_t WAVE[] = {0, 918, 1697, 2217, 2400, 2217, 1697, 918,
                               0, -918, -1697, -2217, -2400, -2217, -1697, -918};
    constexpr size_t PERIOD = sizeof(WAVE) / sizeof(WAVE[0]);
    constexpr size_t TONE_BLOCKS = 165;    // Three 1.65 s bursts, 4.95 s of tone in total.
    constexpr size_t QUIET_BLOCKS = 40;    // 400 ms of silence before, between and after bursts.
    constexpr size_t SETTLE_BLOCKS = 25;   // Allow DMA buffers and acoustics to settle.
    constexpr size_t PHASES = 7;          // Three tone bursts, with silence before and after.
    constexpr float NORMALIZE = 2.0f / (FRAMES * 2400);
    constexpr float MIN_TONE_AMPLITUDE = 128;
    constexpr float MIN_TONE_TO_QUIET_AMPLITUDE = 3;
    int16_t tx[FRAMES * CHANNELS]{};
    int16_t rx[FRAMES * CHANNELS];
    float quiet_power = 0;
    float tone_power = 0;
    auto error = bsp_audio_voice_open(RATE, true);
    if (error == ESP_OK) {
        for (size_t phase = 0; phase < PHASES && error == ESP_OK; ++phase) {
            const bool playing = phase % 2 == 1;
            const size_t blocks = playing ? TONE_BLOCKS : QUIET_BLOCKS;
            for (size_t frame = 0; frame < FRAMES; ++frame) {
                const int16_t sample = playing ? WAVE[frame % PERIOD] : 0;
                tx[frame * CHANNELS] = tx[frame * CHANNELS + 1] = sample;
            }

            float power = 0;
            for (size_t block = 0; block < blocks; ++block) {
                size_t bytes = 0;
                error = bsp_audio_voice_write(tx, sizeof(tx), &bytes, 100);
                if (error != ESP_OK || bytes != sizeof(tx)) {
                    if (error == ESP_OK) error = ESP_ERR_INVALID_SIZE;
                    break;
                }
                error = bsp_audio_voice_read(rx, sizeof(rx), &bytes, 100);
                if (error != ESP_OK || bytes != sizeof(rx)) {
                    if (error == ESP_OK) error = ESP_ERR_INVALID_SIZE;
                    break;
                }
                if (block < SETTLE_BLOCKS) continue;

                // Correlate against sine and cosine so microphone delay can change the phase.
                int64_t sine = 0, cosine = 0;
                for (size_t frame = 0; frame < FRAMES; ++frame) {
                    const int32_t sample = rx[frame * CHANNELS + BSP_AUDIO_VOICE_MIC_SLOT];
                    sine += sample * WAVE[frame % PERIOD];
                    cosine += sample * WAVE[(frame + PERIOD / 4) % PERIOD];
                }
                const float in_phase = sine * NORMALIZE;
                const float quadrature = cosine * NORMALIZE;
                power += in_phase * in_phase + quadrature * quadrature;
            }
            if (error != ESP_OK) break;
            power /= blocks - SETTLE_BLOCKS;
            if (playing) tone_power = phase == 1 ? power : std::min(tone_power, power);
            else quiet_power = std::max(quiet_power, power);
        }
        const auto closed = bsp_audio_voice_close();
        if (error == ESP_OK) error = closed;
    }
    const auto released = bsp_extra_audio_session_release(owner);
    if (error == ESP_OK) error = released;
    if (error != ESP_OK) return error;
    ESP_LOGI(TAG, "1 kHz mic amplitude: weakest burst %.1f, strongest quiet window %.1f",
             std::sqrt(tone_power), std::sqrt(quiet_power));
    if (tone_power < MIN_TONE_AMPLITUDE * MIN_TONE_AMPLITUDE ||
        tone_power < quiet_power * MIN_TONE_TO_QUIET_AMPLITUDE * MIN_TONE_TO_QUIET_AMPLITUDE) {
        return ESP_ERR_NOT_FOUND;
    }
    return error;
}

void check_audio(Result &audio)
{
    show_status("Mic + speaker", "Playing three test tones. Keep the area quiet.");
    const auto error = run_audio_tone_test();
    if (error == ESP_ERR_NOT_FOUND) audio.set(false, "1 kHz tone too weak or masked");
    else audio.set(error, "All three 1 kHz bursts detected");
}

void scan_wifi_band(wifi_band_mode_t band, Result &result)
{
    auto error = esp_wifi_set_band_mode(band);
    if (error != ESP_OK) {
        result.set(error, "");
        return;
    }

    wifi_scan_config_t config{};
    config.show_hidden = true;
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    uint16_t count = 0;
    error = esp_wifi_scan_start(&config, true);
    if (error == ESP_ERR_WIFI_TIMEOUT) esp_wifi_scan_stop();
    if (error == ESP_OK) error = esp_wifi_scan_get_ap_num(&count);
    const auto cleared = esp_wifi_clear_ap_list();
    if (error == ESP_OK) error = cleared;
    if (error != ESP_OK) {
        result.set(error, "");
        return;
    }
    result.status = count ? TestStatus::Passed : TestStatus::NoAccessPoints;
    snprintf(result.detail, sizeof(result.detail), "%u APs found", count);
}

void check_wifi(Result &wifi_2g, Result &wifi_5g)
{
    const auto started = bsp_wifi_start();
    if (started != ESP_OK) {
        wifi_2g.set(started, "");
        wifi_5g.set(started, "");
        return;
    }

    wifi_band_mode_t original_band{};
    const auto read_band = esp_wifi_get_band_mode(&original_band);
    if (read_band == ESP_OK) {
        show_status("Wi-Fi scan", "Searching 2.4 GHz channels...");
        scan_wifi_band(WIFI_BAND_MODE_2G_ONLY, wifi_2g);
        show_status("Wi-Fi scan", "Searching 5 GHz channels...");
        scan_wifi_band(WIFI_BAND_MODE_5G_ONLY, wifi_5g);
        const auto restored = esp_wifi_set_band_mode(original_band);
        if (restored != ESP_OK) ESP_LOGW(TAG, "Restore Wi-Fi band: %s", esp_err_to_name(restored));
    } else {
        wifi_2g.set(read_band, "");
        wifi_5g.set(read_band, "");
    }
}

esp_err_t stop_wifi_for_ble()
{
    // Leave the driver initialized so the desktop can start its own station session.
    const auto error = esp_wifi_stop();
    if (error == ESP_ERR_WIFI_NOT_INIT || error == ESP_ERR_WIFI_NOT_STARTED) return ESP_OK;
    if (error != ESP_OK) return error;

    uint8_t primary = 0;
    wifi_second_chan_t secondary{};
    for (unsigned attempt = 0; attempt < 20; ++attempt) {
        const auto state = esp_wifi_get_home_channel(&primary, &secondary);
        if (state == ESP_ERR_WIFI_NOT_STARTED || state == ESP_ERR_WIFI_NOT_INIT) return ESP_OK;
        if (state != ESP_OK) return state;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    return ESP_ERR_TIMEOUT;
}

void check_bluetooth(Result &result)
{
    show_status("Switching radios", "Stopping Wi-Fi before the Bluetooth scan...");
    const auto wifi_stopped = stop_wifi_for_ble();
    if (wifi_stopped != ESP_OK) {
        result.status = TestStatus::Failed;
        snprintf(result.detail, sizeof(result.detail), "Wi-Fi stop: %s", esp_err_to_name(wifi_stopped));
        ESP_LOGW(TAG, "BLE skipped, Wi-Fi stop not confirmed: %s", esp_err_to_name(wifi_stopped));
        return;
    }

    ESP_LOGI(TAG, "Wi-Fi stopped; waiting %u ms before BLE", WIFI_TO_BLE_DELAY_MS);
    vTaskDelay(pdMS_TO_TICKS(WIFI_TO_BLE_DELAY_MS));
    show_status("Bluetooth LE scan", "Searching for nearby BLE advertisements...");
    unsigned count = 0;
    bool overflow = false;
    const auto error = factory_ble_scan(count, overflow);
    if (error != ESP_OK) {
        result.set(error, "");
        return;
    }
    result.status = count ? TestStatus::Passed : TestStatus::NoDevices;
    snprintf(result.detail, sizeof(result.detail), "%u%s devices found", count, overflow ? "+" : "");
}

Action show_results(const Result (&results)[9], const char *footer)
{
    bsp_display_lock(0);
    reset_page();
    label(screen, "Factory test results", 16, 9, &lv_font_montserrat_24);
    int y = 41;
    for (const auto &result : results) {
        const auto &style = result.style();
        label(screen, result.name, 16, y, &lv_font_montserrat_16);
        auto *status = label(screen, style.text, 0, y, &lv_font_montserrat_16, style.color);
        lv_obj_align(status, LV_ALIGN_TOP_RIGHT, -16, y);
        label(screen, result.detail, 16, y + 18, &lv_font_montserrat_14, MUTED);
        y += 34;
    }
    constexpr int BUTTON_WIDTH = (WIDTH - 36) / 2;
    button("Retry tests", 12, 362, BUTTON_WIDTH, Retry);
    button("Enter desktop", WIDTH - 12 - BUTTON_WIDTH, 362, BUTTON_WIDTH, Desktop);
    label(screen, footer, 16, 423, &lv_font_montserrat_14, MUTED);
    bsp_display_unlock();
    return wait_for_action();
}
} // namespace

void factory_inspection_run()
{
    if (inspection_completed()) return;
    startup_task = xTaskGetCurrentTaskHandle();

    bsp_display_lock(0);
    auto *previous = lv_screen_active();
    auto *input = bsp_display_get_input_dev();
    auto *touch_timer = input ? lv_indev_get_read_timer(input) : nullptr;
    if (touch_timer) lv_timer_set_period(touch_timer, 8);
    screen = lv_obj_create(nullptr);
    lv_obj_remove_style_all(screen);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xff0000), 0);
    lv_screen_load(screen);
    bsp_display_unlock();
    const auto shown = bsp_display_show();
    if (shown != ESP_OK) ESP_LOGE(TAG, "Initial display: %s", esp_err_to_name(shown));

    while (true) {
        show_colors();
        Result results[] = {{"Battery"}, {"microSD read"}, {"QMI8658"}, {"AXP2101"},
                            {"PCF85063"}, {"Mic + speaker"}, {"2.4 GHz Wi-Fi"}, {"5 GHz Wi-Fi"},
                            {"Bluetooth LE"}};
        show_status("Checking hardware", "Reading battery, microSD and sensors...");
        check_peripherals(results[0], results[1], results[2], results[3], results[4]);
        check_audio(results[5]);
        check_wifi(results[6], results[7]);
        check_bluetooth(results[8]);
        const bool touch_confirmed = run_touch_page();
        for (const auto &result : results)
            ESP_LOGI(TAG, "%s %s: %s", result.name, result.style().text, result.detail);

        auto action = show_results(results, touch_confirmed ? "BOOT exits without saving"
                                                           : "BOOT exits. Test repeats on next boot.");
        if (action == Desktop && touch_confirmed) {
            const auto saved = save_completion();
            if (saved != ESP_OK) {
                ESP_LOGE(TAG, "Save completion: %s", esp_err_to_name(saved));
                action = show_results(results, "Save failed. Tests will run again on boot.");
            }
        }
        if (action != Retry) break;
    }

    bsp_display_lock(0);
    if (touch_timer) lv_timer_set_period(touch_timer, LV_DEF_REFR_PERIOD);
    lv_screen_load(previous);
    lv_obj_delete(screen);
    bsp_display_unlock();
}
