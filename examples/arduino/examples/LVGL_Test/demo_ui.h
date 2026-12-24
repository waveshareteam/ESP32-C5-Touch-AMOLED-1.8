#pragma once
#include "lvgl.h"

// 2 x 16 lines, 23 KiB total. The LCD keeps the rest of the image in GRAM.
#define STRIP_BYTES (368 * 16 * 2)
#include "src/demos/lv_demos.h"

// The CO5300 requires even starts and even widths/heights.
static void align_window(lv_event_t *e)
{
    lv_area_t *a = (lv_area_t *)lv_event_get_param(e);
    a->x1 &= ~1;
    a->y1 &= ~1;
    a->x2 |= 1;
    a->y2 |= 1;
}

static void read_pointer(lv_indev_t *dev, lv_indev_data_t *data)
{
    (void)dev;
    uint8_t b[5];
    data->state = LV_INDEV_STATE_RELEASED;
    if (!read_touch(b) || (b[0] & 15) != 1 || (b[1] >> 6) == 1) return;
    int x = ((b[1] & 15) << 8) | b[2];
    int y = ((b[3] & 15) << 8) | b[4];
    data->point.x = x < 368 ? x : 367;
    data->point.y = y < 448 ? y : 447;
    data->state = LV_INDEV_STATE_PRESSED;
}

static void start_ui(void)
{
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *display = lv_display_create(368, 448);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    uint32_t caps = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    void *first = heap_caps_malloc(STRIP_BYTES, caps);
    void *second = heap_caps_malloc(STRIP_BYTES, caps);
    ESP_ERROR_CHECK(first && second ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_buffers(display, first, second, STRIP_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, align_window, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_set_flush_cb(display, send_pixels);
    lv_display_set_flush_wait_cb(display, wait_pixels);
    lv_indev_t *input = lv_indev_create();
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(input, read_pointer);
    lv_demo_widgets();
}
