#include "factory/board.h"

#include <algorithm>
#include <atomic>
#include <initializer_list>
#include "esp_check.h"
#include "freertos/semphr.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_cst816s.h"
#include "esp_lv_adapter.h"

static const char *TAG = "factory_display";
static esp_lcd_panel_io_handle_t panel_io;
static esp_lcd_touch_handle_t touch;
static esp_lcd_panel_io_handle_t touch_io;
static lv_display_t *display;
static lv_indev_t *input;
static std::atomic<int> brightness{70};
static SemaphoreHandle_t te_signal;

static void IRAM_ATTR on_te_edge(void *)
{
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(te_signal, &wake);
    if (wake) portYIELD_FROM_ISR();
}

static void wait_for_te(lv_event_t *)
{
    static unsigned misses = 0;
    static unsigned frames = 0;
    // Once TE is missing, probe only once per 60 updates so the UI stays responsive.
    if (misses >= 3 && ++frames % 60 != 0) return;
    xSemaphoreTake(te_signal, 0);
    if (xSemaphoreTake(te_signal, pdMS_TO_TICKS(22)) == pdTRUE) {
        if (misses >= 3) ESP_LOGI(TAG, "TE signal restored");
        misses = 0;
    } else if (++misses == 3) {
        ESP_LOGW(TAG, "TE timeout; sending without synchronization");
    }
}

static esp_err_t register_te()
{
    te_signal = xSemaphoreCreateBinary();
    if (!te_signal) return ESP_ERR_NO_MEM;
    const gpio_config_t gpio = {
        .pin_bit_mask = 1ULL << BSP_LCD_TE, .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE, .intr_type = GPIO_INTR_POSEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&gpio), TAG, "TE GPIO");
    const esp_err_t ret = gpio_install_isr_service(0);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) return ret;
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(BSP_LCD_TE, on_te_edge, nullptr), TAG, "TE interrupt");
    lv_display_add_event_cb(display, wait_for_te, LV_EVENT_RENDER_START, nullptr);
    return ESP_OK;
}

static esp_err_t write_panel(uint8_t command, uint8_t value)
{
    const int qspi_command = (0x02 << 24) | (command << 8);
    return esp_lcd_panel_io_tx_param(panel_io, qspi_command, &value, 1);
}

static void align_co5300_area(lv_area_t *area, void *)
{
    static_assert(BSP_LCD_H_RES % 2 == 0 && BSP_LCD_V_RES % 2 == 0);
    // CO5300 address windows start at even coordinates and cover pairs of pixels.
    // LVGL area ends are inclusive, so round them up to the next odd coordinate.
    area->x1 &= ~1;
    area->y1 &= ~1;
    area->x2 |= 1;
    area->y2 |= 1;
}

static void clamp_touch(esp_lcd_touch_handle_t, uint16_t *x, uint16_t *y,
                        uint16_t *, uint8_t *count, uint8_t capacity)
{
    for (uint8_t i = 0; i < std::min(*count, capacity); ++i) {
        x[i] = std::min<uint16_t>(x[i], BSP_LCD_H_RES - 1);
        y[i] = std::min<uint16_t>(y[i], BSP_LCD_V_RES - 1);
    }
}

static esp_err_t start_touch()
{
    constexpr uint8_t reset = IO_EXPANDER_PIN_NUM_0;
    ESP_RETURN_ON_ERROR(bsp_io_expander_set_dir(reset, IO_EXPANDER_OUTPUT), TAG, "TP_RESET direction");
    ESP_RETURN_ON_ERROR(bsp_io_expander_set_level(reset, 0), TAG, "TP_RESET assert");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(bsp_io_expander_set_level(reset, 1), TAG, "TP_RESET release");
    vTaskDelay(pdMS_TO_TICKS(80));

    auto bus = bsp_i2c_get_handle();
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, BSP_TOUCH_I2C_ADDRESS, 80), TAG, "Touch probe at 0x15");
    esp_lcd_panel_io_i2c_config_t io = ESP_LCD_TOUCH_IO_I2C_CST816S_CONFIG();
    io.scl_speed_hz = 100000;
    io.dev_addr = BSP_TOUCH_I2C_ADDRESS;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io, &touch_io), TAG, "Touch IO");

    uint8_t id[3]{};
    esp_err_t ret = esp_lcd_panel_io_rx_param(touch_io, 0xA7, id, sizeof(id));
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Touch registers A7-A9: %02X %02X %02X", id[0], id[1], id[2]);
        // CST816 family and compatible CST820. An address ACK alone is insufficient.
        switch (id[0]) {
        case 0xB4: case 0xB5: case 0xB6: case 0xB7:
            break;
        default:
            ESP_LOGE(TAG, "Unsupported touch chip ID 0x%02X", id[0]);
            ret = ESP_ERR_NOT_SUPPORTED;
        }
    }

    if (ret == ESP_OK) {
        esp_lcd_touch_config_t config{};
        config.x_max = BSP_LCD_H_RES;
        config.y_max = BSP_LCD_V_RES;
        config.rst_gpio_num = GPIO_NUM_NC;
        config.int_gpio_num = GPIO_NUM_3;
        config.process_coordinates = clamp_touch;
        ret = esp_lcd_touch_new_i2c_cst816s(touch_io, &config, &touch);
    }
    if (ret == ESP_OK) {
        const esp_lv_adapter_touch_config_t config = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(display, touch);
        input = esp_lv_adapter_register_touch(&config);
        if (!input) ret = ESP_ERR_NO_MEM;
    }
    if (ret != ESP_OK) {
        if (touch) esp_lcd_touch_del(touch);
        touch = nullptr;
        esp_lcd_panel_io_del(touch_io);
        touch_io = nullptr;
    }
    return ret;
}

esp_err_t bsp_factory_display_start(esp_err_t *touch_status)
{
    *touch_status = ESP_ERR_INVALID_STATE;
    ESP_RETURN_ON_ERROR(bsp_display_init_panel(40000000, &panel_io), TAG, "CO5300 panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(bsp_display.panel_handle, false), TAG, "Display off during startup");
    esp_lv_adapter_config_t adapter = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    // Gravity runs Chipmunk collision detection from its LVGL timer.
    adapter.task_stack_size = 12 * 1024;
    ESP_RETURN_ON_ERROR(esp_lv_adapter_init(&adapter), TAG, "LVGL adapter");
    esp_lv_adapter_display_config_t config{};
    config.panel = bsp_display.panel_handle;
    config.panel_io = panel_io;
    config.profile.interface = ESP_LV_ADAPTER_PANEL_IF_OTHER;
    config.profile.rotation = ESP_LV_ADAPTER_ROTATE_0;
    config.profile.hor_res = BSP_LCD_H_RES;
    config.profile.ver_res = BSP_LCD_V_RES;
    config.profile.buffer_height = 16;
    config.profile.require_double_buffer = true;
    // TE can be absent on some assemblies. DMA completion owns buffer release.
    config.tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE;
    display = esp_lv_adapter_register_display(&config);
    if (!display) {
        esp_lv_adapter_deinit();
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t rounder = esp_lv_adapter_set_area_rounder_cb(display, align_co5300_area, nullptr);
    if (rounder != ESP_OK) {
        esp_lv_adapter_unregister_display(display);
        display = nullptr;
        esp_lv_adapter_deinit();
        ESP_LOGE(TAG, "CO5300 refresh alignment: %s", esp_err_to_name(rounder));
        return rounder;
    }
    const esp_err_t te = register_te();
    if (te != ESP_OK) {
        if (te_signal) vSemaphoreDelete(te_signal);
        te_signal = nullptr;
        ESP_LOGW(TAG, "TE initialization: %s", esp_err_to_name(te));
    }
    *touch_status = start_touch();
    ESP_RETURN_ON_ERROR(bsp_display_brightness_set(brightness.load()), TAG, "Initial brightness");
    ESP_LOGI(TAG, "CO5300 %dx%d, QSPI 40 MHz, 2 x 16-line RGB565 buffers",
             BSP_LCD_H_RES, BSP_LCD_V_RES);
    return esp_lv_adapter_start();
}

lv_display_t *bsp_display_get(void) { return display; }
lv_indev_t *bsp_display_get_input_dev(void) { return input; }

bool bsp_display_lock(uint32_t timeout_ms)
{
    return esp_lv_adapter_lock(!timeout_ms || timeout_ms == UINT32_MAX ? -1 : int32_t(timeout_ms)) == ESP_OK;
}

void bsp_display_unlock(void) { esp_lv_adapter_unlock(); }

esp_err_t bsp_display_show(void)
{
    if (!bsp_display_lock(1000)) return ESP_ERR_TIMEOUT;
    lv_refr_now(display);
    const esp_err_t ret = esp_lcd_panel_disp_on_off(bsp_display.panel_handle, true);
    bsp_display_unlock();
    return ret;
}

esp_err_t bsp_display_brightness_set(int value)
{
    if (value < 5 || value > 100) return ESP_ERR_INVALID_ARG;
    if (!panel_io || !bsp_display_lock(1000)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = write_panel(0x53, 0x20);
    if (ret == ESP_OK) ret = write_panel(0x51, (value * 255 + 50) / 100);
    if (ret == ESP_OK) brightness.store(value);
    bsp_display_unlock();
    return ret;
}

int bsp_display_brightness_get(void) { return brightness.load(); }
