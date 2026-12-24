#include "Display_Test.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include <stdint.h>

#define BSP_LCD_COLOR_BAR_COUNT 8

static const char *TAG = "display_test";

static const struct {
    uint16_t color;
    const char *name;
} test_colors[] = {
    {0xF800, "red"},
    {0x07E0, "green"},
    {0x001F, "blue"},
    {0xFFFF, "white"},
    {0x0000, "black"},
};

static const uint16_t colorbar_palette[BSP_LCD_COLOR_BAR_COUNT] = {
    0xF800, 0xFFE0, 0x07E0, 0x07FF,
    0x001F, 0xF81F, 0xFFFF, 0x0000,
};

static uint16_t *display_draw_buffer = NULL;

static void display_fill_buffer(uint16_t *buffer, size_t pixel_count, uint16_t color)
{
    size_t i = 0;

    while (i < pixel_count) {
        buffer[i] = __builtin_bswap16(color);
        i++;
    }
}

static void display_fill_colorbar_buffer(uint16_t *buffer, uint16_t lines)
{
    const uint16_t bar_width = BSP_LCD_H_RES / BSP_LCD_COLOR_BAR_COUNT;
    uint16_t y = 0;

    while (y < lines) {
        uint16_t x = 0;

        while (x < BSP_LCD_H_RES) {
            uint16_t idx = (uint16_t)(x / bar_width);
            if (idx >= BSP_LCD_COLOR_BAR_COUNT) {
                idx = (uint16_t)(BSP_LCD_COLOR_BAR_COUNT - 1);
            }
            buffer[((size_t)y * BSP_LCD_H_RES) + x] = __builtin_bswap16(colorbar_palette[idx]);
            x++;
        }
        y++;
    }
}

static esp_err_t display_flush_buffer(uint16_t *buffer, uint16_t start_y, uint16_t lines)
{
    return esp_lcd_panel_draw_bitmap(
        bsp_display.panel_handle,
        0,
        start_y,
        BSP_LCD_H_RES,
        start_y + lines,
        buffer);
}

static esp_err_t display_flush_frame_buffer(uint16_t *buffer)
{
    const uint16_t transfer_lines =
        BSP_LCD_MAX_TRANSFER_BYTES / (BSP_LCD_H_RES * (BSP_LCD_BITS_PER_PIXEL / 8));
    uint16_t start_y = 0;
    uint32_t chunk_count = 0;

    if (transfer_lines == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Align the start of GRAM writes with the panel's vertical blanking
     * period (TE signal) so the write position stays ahead of the scan. */
    ESP_RETURN_ON_ERROR(bsp_display_wait_vsync(100), TAG, "wait vsync failed");

    while (start_y < BSP_LCD_V_RES) {
        const uint16_t lines = ((BSP_LCD_V_RES - start_y) > transfer_lines) ?
                               transfer_lines : (BSP_LCD_V_RES - start_y);
        ESP_RETURN_ON_ERROR(
            display_flush_buffer(buffer + ((size_t)start_y * BSP_LCD_H_RES), start_y, lines),
            TAG,
            "flush frame failed");
        start_y += lines;
        chunk_count++;
    }

    /* draw_bitmap() only enqueues DMA transactions (trans_queue_depth=10);
     * wait until every chunk has actually been transmitted before the
     * caller rewrites the buffer on the next frame. */
    while (chunk_count-- > 0) {
        ESP_RETURN_ON_ERROR(bsp_display_wait_trans_done(100), TAG, "wait trans done failed");
    }

    return ESP_OK;
}

static uint16_t *display_acquire_draw_buffer(void)
{
    if (bsp_display.back_buffer == NULL) {
        return bsp_display.front_buffer;
    }

    if (display_draw_buffer == bsp_display.front_buffer) {
        display_draw_buffer = bsp_display.back_buffer;
    } else {
        display_draw_buffer = bsp_display.front_buffer;
    }

    return display_draw_buffer;
}

static esp_err_t display_colorbar(void)
{
    uint16_t *buffer = display_acquire_draw_buffer();

    display_fill_colorbar_buffer(buffer, BSP_LCD_V_RES);
    return display_flush_frame_buffer(buffer);
}

static esp_err_t display_fill_color(uint16_t color)
{
    uint16_t *buffer = display_acquire_draw_buffer();

    display_fill_buffer(buffer, (size_t)BSP_LCD_H_RES * BSP_LCD_V_RES, color);
    return display_flush_frame_buffer(buffer);
}

void display_colorbar_run(void)
{
    size_t color_index = 0;

    ESP_ERROR_CHECK(bsp_board_init());
    ESP_ERROR_CHECK(bsp_display_init());
    display_draw_buffer = bsp_display.front_buffer;

    ESP_LOGI(TAG, "Draw RGB colorbar");
    ESP_ERROR_CHECK(display_colorbar());
    vTaskDelay(pdMS_TO_TICKS(1000));

    while (true) {
        ESP_LOGI(TAG, "Fill solid color: %s", test_colors[color_index].name);
        ESP_ERROR_CHECK(display_fill_color(test_colors[color_index].color));
        vTaskDelay(pdMS_TO_TICKS(5));
        color_index++;
        if (color_index >= sizeof(test_colors) / sizeof(test_colors[0])) {
            color_index = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
