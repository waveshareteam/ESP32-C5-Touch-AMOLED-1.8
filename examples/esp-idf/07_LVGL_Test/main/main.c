#include "esp_lcd_panel_ops.h"
#include "bsp/esp32-c5-touch-amoled-1.8.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

static SemaphoreHandle_t done;
static i2c_master_dev_handle_t touch;

static uint32_t tick_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool read_touch(uint8_t *bytes)
{
    const uint8_t reg = 0x02;
    return touch && i2c_master_transmit_receive(touch, &reg, 1, bytes, 5, 20) == ESP_OK;
}

static bool IRAM_ATTR on_done(esp_lcd_panel_io_handle_t io,
                              esp_lcd_panel_io_event_data_t *event, void *ctx)
{
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(done, &wake);
    return wake == pdTRUE;
}

static void send_pixels(lv_display_t *disp, const lv_area_t *a, uint8_t *px)
{
    (void)disp;
    // CO5300 QSPI expects the high byte of each RGB565 pixel first.
    lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(bsp_display.panel_handle, a->x1, a->y1,
                                             a->x2 + 1, a->y2 + 1, px));
}

static void wait_pixels(lv_display_t *disp)
{
    (void)disp;
    ESP_ERROR_CHECK(xSemaphoreTake(done, pdMS_TO_TICKS(250)) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT);
}

#include "demo_ui.h"

void app_main(void)
{
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_ERROR_CHECK(bsp_display_init_panel(40000000, &io));
    done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(done ? ESP_OK : ESP_ERR_NO_MEM);
    const esp_lcd_panel_io_callbacks_t callbacks = {.on_color_trans_done = on_done};
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io, &callbacks, NULL));
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x15,
        .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &touch));
    uint8_t report[5];
    if (!read_touch(report)) ESP_LOGW("LVGL", "Touch 0x15 unavailable, polling will continue");
    start_ui();
    ESP_LOGI("LVGL", "368x448 RGB565, internal DMA buffers");
    while (true) {
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

