#include "video_init.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include "esp_timer.h"
#include <stdatomic.h>
#include "freertos/idf_additions.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_heap_caps.h"

#include "media_files.h"       
#include "esp_jpeg_dec.h"     
#include "esp_lv_adapter.h"  
#include "lvgl.h"


#define VIDEO_W   360
#define VIDEO_H   360




/* 事件组和事件位 */
static EventGroupHandle_t s_video_evt = NULL;

#define VIDEO_EVT_PLAY      (1 << 0)  
#define VIDEO_EVT_STOP      (1 << 1)
#define VIDEO_EVT_REQUEST_STOP (1 << 2)
#define VIDEO_EVT_EXIT (1 << 3)
#define VIDEO_EVT_EXITED (1 << 4)
#define STRIP_ROWS 8
#define PREVIEW_SIZE 320
static atomic_bool s_finished;
static atomic_bool s_cancelled;
static atomic_bool s_scan_ready;
static atomic_bool s_play_pending;
static atomic_bool s_video_error;
static atomic_bool s_task_exited;
static media_files_t s_files;
static char s_scan_message[96];
static lv_obj_t *s_root, *s_message;
static lv_timer_t *s_ui_timer;

static const char *TAG = "video_player_dummy";

typedef struct {
    TaskHandle_t play_task_handle;

    char current_file[1024];   // 当前要播放的文件

    lv_display_t      *disp;
    jpeg_dec_handle_t  jpeg;
    uint16_t          *framebuf;
    uint16_t *dma_strip;
} video_player_t;

static video_player_t s_player;
static lv_obj_t * video_paly_bg = NULL;






static esp_err_t video_player_play_path(const char *path)
{
    if (!path) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_player.play_task_handle || !s_video_evt) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 设置当前文件路径 */
    if (strlen(path) >= sizeof(s_player.current_file)) return ESP_ERR_INVALID_SIZE;
    strcpy(s_player.current_file, path);

    /* 发送 PLAY 事件 */
    xEventGroupSetBits(s_video_evt, VIDEO_EVT_PLAY);
    return ESP_OK;
}

void video_player_stop(void)
{
    atomic_store(&s_cancelled,true);
    if(s_video_evt) {
        xEventGroupClearBits(s_video_evt,VIDEO_EVT_PLAY);
        xEventGroupSetBits(s_video_evt,VIDEO_EVT_REQUEST_STOP);
    }
    // Only the GUI thread changes dummy-draw mode. Workers never take LVGL's lock.
    if(s_player.disp) esp_lv_adapter_set_dummy_draw(s_player.disp,false);
}


static esp_err_t video_dummy_init(video_player_t *vp)
{
    size_t buf_size = VIDEO_W * VIDEO_H * sizeof(uint16_t);

    // Decoder output stays in aligned PSRAM; only small strips occupy DMA RAM.
    vp->framebuf = (uint16_t *)heap_caps_aligned_calloc(16,1,buf_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!vp->framebuf) {
        ESP_LOGE(TAG, "no mem for framebuf");
        return ESP_ERR_NO_MEM;
    }

    vp->dma_strip=heap_caps_aligned_alloc(16,PREVIEW_SIZE*STRIP_ROWS*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    if(!vp->dma_strip) { heap_caps_free(vp->framebuf); vp->framebuf=NULL; return ESP_ERR_NO_MEM; }
    jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
    cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_BE;

    jpeg_error_t jerr = jpeg_dec_open(&cfg, &vp->jpeg);
    if (jerr != JPEG_ERR_OK) {
        ESP_LOGE(TAG, "jpeg_dec_open failed");
        heap_caps_free(vp->dma_strip); vp->dma_strip=NULL;
        heap_caps_free(vp->framebuf);
        vp->framebuf = NULL;
        return ESP_FAIL;
    }

    return ESP_OK;
}

static void video_dummy_deinit(video_player_t *vp)
{
    heap_caps_free(vp->dma_strip); vp->dma_strip=NULL;
    if (vp->jpeg) {
        jpeg_dec_close(vp->jpeg);
        vp->jpeg = NULL;
    }
    if (vp->framebuf) {
        heap_caps_free(vp->framebuf);
        vp->framebuf = NULL;
    }
}

static esp_err_t video_draw_frame(video_player_t *vp, uint8_t *jpeg, size_t bytes)
{
    if (atomic_load(&s_cancelled)) return ESP_ERR_INVALID_STATE;
    jpeg_dec_io_t io = {
        .inbuf     = jpeg,
        .inbuf_len = (int)bytes,
        .outbuf    = (uint8_t *)vp->framebuf,
    };

    jpeg_dec_header_info_t info;
    if (jpeg_dec_parse_header(vp->jpeg, &io, &info) != JPEG_ERR_OK ||
        !info.width || !info.height || info.width > VIDEO_W || info.height > VIDEO_H)
        return ESP_ERR_INVALID_SIZE;

    int outbuf_len = 0;
    if (jpeg_dec_get_outbuf_len(vp->jpeg, &outbuf_len) != JPEG_ERR_OK || outbuf_len <= 0 ||
        outbuf_len > (int)(VIDEO_W * VIDEO_H * sizeof(uint16_t)))
        return ESP_ERR_INVALID_SIZE;
    if (jpeg_dec_process(vp->jpeg, &io) != JPEG_ERR_OK) return ESP_ERR_INVALID_RESPONSE;

    unsigned width = PREVIEW_SIZE, height = info.height * width / info.width;
    if (height > PREVIEW_SIZE) {
        height = PREVIEW_SIZE;
        width = info.width * height / info.height;
    }
    // Direct video transfers use the same even CO5300 address windows as LVGL.
    width = (width < 2 ? 2 : width) & ~1U;
    height = (height < 2 ? 2 : height) & ~1U;
    const int left = ((BSP_LCD_H_RES - width) / 2) & ~1;
    const int top = ((BSP_LCD_V_RES - height) / 2) & ~1;
    for (unsigned y = 0; y < height; y += STRIP_ROWS) {
        if (atomic_load(&s_cancelled)) return ESP_ERR_INVALID_STATE;
        const unsigned rows = height - y < STRIP_ROWS ? height - y : STRIP_ROWS;
        for (unsigned row = 0; row < rows; ++row)
            for (unsigned x = 0; x < width; ++x)
                vp->dma_strip[row * width + x] =
                    vp->framebuf[((y + row) * info.height / height) * info.width + x * info.width / width];
        esp_err_t ret = esp_lv_adapter_dummy_draw_blit(vp->disp, left, top + y, left + width,
                                                       top + y + rows, vp->dma_strip, true);
        if (ret != ESP_OK) return ret;
    }
    return ESP_OK;
}

enum { AVI_JPEG_BYTES_MAX = 512 * 1024 };
typedef struct {
    uint8_t id[4];
    uint32_t start, size, next;
} avi_chunk_t;

static uint32_t le32(const uint8_t *value)
{
    return (uint32_t)value[0] | (uint32_t)value[1] << 8 |
           (uint32_t)value[2] << 16 | (uint32_t)value[3] << 24;
}

static bool read_at(FILE *file, uint32_t offset, void *buffer, size_t bytes)
{
    return fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, bytes, file) == bytes;
}

static bool read_chunk(FILE *file, uint32_t offset, uint32_t limit, avi_chunk_t *chunk)
{
    uint8_t header[8];
    if (offset > limit || limit - offset < sizeof(header) ||
        !read_at(file, offset, header, sizeof(header))) return false;
    const uint32_t size = le32(header + 4);
    const uint32_t start = offset + sizeof(header);
    const uint32_t available = limit - start;
    if (size > available || (size & 1U) > available - size) return false;
    memcpy(chunk->id, header, 4);
    chunk->start = start;
    chunk->size = size;
    chunk->next = start + size + (size & 1U);
    return true;
}

static bool read_avi_header(FILE *file, uint32_t limit, uint32_t *period, unsigned *video_stream)
{
    unsigned stream = 0;
    *video_stream = UINT_MAX;
    for (uint32_t pos = 12; pos < limit && !atomic_load(&s_cancelled);) {
        avi_chunk_t chunk;
        if (!read_chunk(file, pos, limit, &chunk)) return false;
        pos = chunk.next;
        if (memcmp(chunk.id, "LIST", 4) || chunk.size < 4) continue;
        uint8_t type[4];
        if (!read_at(file, chunk.start, type, sizeof(type))) return false;
        if (memcmp(type, "hdrl", 4)) continue;

        const uint32_t end = chunk.start + chunk.size;
        for (uint32_t off = chunk.start + 4; off < end;) {
            avi_chunk_t item;
            if (!read_chunk(file, off, end, &item)) return false;
            off = item.next;
            uint8_t data[40];
            if (!memcmp(item.id, "avih", 4)) {
                if (item.size < sizeof(data) || !read_at(file, item.start, data, sizeof(data))) return false;
                *period = le32(data);
                const uint32_t width = le32(data + 32), height = le32(data + 36);
                if (!width || width > VIDEO_W || !height || height > VIDEO_H) return false;
            } else if (!memcmp(item.id, "LIST", 4) && item.size >= 4) {
                if (!read_at(file, item.start, type, sizeof(type))) return false;
                if (memcmp(type, "strl", 4)) continue;
                const uint32_t list_end = item.start + item.size;
                for (uint32_t sub = item.start + 4; sub < list_end;) {
                    avi_chunk_t entry;
                    if (!read_chunk(file, sub, list_end, &entry)) return false;
                    sub = entry.next;
                    if (memcmp(entry.id, "strh", 4)) continue;
                    if (entry.size < 8 || !read_at(file, entry.start, data, 8)) return false;
                    if (!memcmp(data, "vidsMJPG", 8)) *video_stream = stream;
                    break;
                }
                ++stream;
            }
        }
        return *period >= 10000 && *period <= 1000000 && *video_stream <= 99;
    }
    return false;
}

static esp_err_t play_movi(video_player_t *vp, FILE *file, uint32_t pos, uint32_t limit,
                           uint32_t period, unsigned stream, uint8_t *jpeg, unsigned depth,
                           int64_t *next_frame, unsigned *frame_count)
{
    const uint8_t tens = '0' + stream / 10, ones = '0' + stream % 10;
    while (pos < limit && !atomic_load(&s_cancelled)) {
        avi_chunk_t chunk;
        if (!read_chunk(file, pos, limit, &chunk)) return ESP_ERR_INVALID_RESPONSE;
        pos = chunk.next;
        if (!memcmp(chunk.id, "LIST", 4) && chunk.size >= 4 && depth == 0) {
            uint8_t type[4];
            if (!read_at(file, chunk.start, type, sizeof(type))) return ESP_FAIL;
            if (!memcmp(type, "rec ", 4)) {
                esp_err_t ret = play_movi(vp, file, chunk.start + 4, chunk.start + chunk.size,
                                          period, stream, jpeg, 1, next_frame, frame_count);
                if (ret != ESP_OK) return ret;
            }
            continue;
        }
        if (chunk.id[0] != tens || chunk.id[1] != ones || chunk.id[2] != 'd' ||
            (chunk.id[3] != 'c' && chunk.id[3] != 'b')) continue;
        if (!chunk.size || chunk.size > AVI_JPEG_BYTES_MAX ||
            !read_at(file, chunk.start, jpeg, chunk.size)) return ESP_ERR_INVALID_SIZE;
        while (!atomic_load(&s_cancelled) && esp_timer_get_time() < *next_frame)
            vTaskDelay(pdMS_TO_TICKS(5));
        const int64_t now = esp_timer_get_time();
        esp_err_t ret = video_draw_frame(vp, jpeg, chunk.size);
        if (ret != ESP_OK) return ret;
        ++*frame_count;
        *next_frame = now + period;
    }
    return ESP_OK;
}

static esp_err_t play_file(video_player_t *vp, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return ESP_ERR_NOT_FOUND;
    esp_err_t ret = ESP_ERR_INVALID_RESPONSE;
    uint8_t *jpeg = NULL;
    uint8_t header[12];
    const long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (size < (long)sizeof(header) || !read_at(file, 0, header, sizeof(header)) ||
        memcmp(header, "RIFF", 4) || memcmp(header + 8, "AVI ", 4)) goto done;
    const uint32_t riff_size = le32(header + 4);
    if (riff_size < 4 || riff_size > (uint32_t)size - 8) goto done;
    const uint32_t limit = riff_size + 8;
    uint32_t period = 0;
    unsigned stream;
    if (!read_avi_header(file, limit, &period, &stream)) goto done;

    for (uint32_t pos = 12; pos < limit && !atomic_load(&s_cancelled);) {
        avi_chunk_t chunk;
        if (!read_chunk(file, pos, limit, &chunk)) break;
        pos = chunk.next;
        if (memcmp(chunk.id, "LIST", 4) || chunk.size < 4 ||
            !read_at(file, chunk.start, header, 4) || memcmp(header, "movi", 4)) continue;
        jpeg = heap_caps_aligned_alloc(16, AVI_JPEG_BYTES_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!jpeg) { ret = ESP_ERR_NO_MEM; break; }
        unsigned frames = 0;
        const int64_t started = esp_timer_get_time();
        int64_t next_frame = started;
        ret = play_movi(vp, file, chunk.start + 4, chunk.start + chunk.size,
                        period, stream, jpeg, 0, &next_frame, &frames);
        if (ret == ESP_OK && !frames) ret = ESP_ERR_INVALID_RESPONSE;
        ESP_LOGI(TAG, "Video: %u frames in %lld ms, %s", frames,
                 (long long)((esp_timer_get_time() - started) / 1000), esp_err_to_name(ret));
        break;
    }

done:
    heap_caps_free(jpeg);
    fclose(file);
    return ret;
}

static bool scan_cancelled(void *unused)
{
    (void)unused;
    return atomic_load(&s_cancelled);
}

static void video_player_task(void *arg)
{
    video_player_t *vp = (video_player_t *)arg;

    const esp_err_t card = bsp_sdcard_acquire();
    if (card == ESP_OK) {
        media_files_scan(BSP_SD_MOUNT_POINT "/video", ".avi", NULL, &s_files,
                         scan_cancelled, NULL, s_scan_message, sizeof(s_scan_message));
        bsp_sdcard_release();
    } else {
        snprintf(s_scan_message, sizeof(s_scan_message), "SD card unavailable");
    }
    atomic_store(&s_scan_ready, true);
    if (scan_cancelled(NULL) || s_files.count == 0) {
        atomic_store(&s_task_exited, true);
        xEventGroupSetBits(s_video_evt, VIDEO_EVT_EXITED);
        vTaskDeleteWithCaps(NULL);
        return;
    }

    if (video_dummy_init(vp) != ESP_OK) {
        atomic_store(&s_video_error, true);
        atomic_store(&s_finished, true);
        atomic_store(&s_task_exited, true);
        xEventGroupSetBits(s_video_evt, VIDEO_EVT_EXITED);
        vTaskDeleteWithCaps(NULL);
        return;
    }
    for (;;) {
        const EventBits_t events = xEventGroupWaitBits(
            s_video_evt, VIDEO_EVT_PLAY | VIDEO_EVT_REQUEST_STOP | VIDEO_EVT_EXIT,
            pdTRUE, pdFALSE, portMAX_DELAY);
        if (events & VIDEO_EVT_EXIT) break;
        if ((events & VIDEO_EVT_PLAY) && !atomic_load(&s_cancelled)) {
            esp_err_t ret = bsp_sdcard_acquire();
            if (ret == ESP_OK) {
                ret = play_file(vp, vp->current_file);
                bsp_sdcard_release();
            }
            if (!atomic_load(&s_cancelled)) {
                atomic_store(&s_video_error, ret != ESP_OK);
                atomic_store(&s_finished, true);
            }
        }
        atomic_store(&s_play_pending, false);
    }
    video_dummy_deinit(vp);
    atomic_store(&s_task_exited, true);
    xEventGroupSetBits(s_video_evt,VIDEO_EVT_EXITED);
    vTaskDeleteWithCaps(NULL);
}

void video_player_start(lv_display_t *disp)
{
    /* Reopening the APP reuses its player instead of leaking another worker. */
    if (s_player.play_task_handle) {
        if (!atomic_load(&s_task_exited)) return;
        s_player.play_task_handle = NULL;
    }
    memset(&s_player, 0, sizeof(s_player));
    s_player.disp            = disp;
    s_player.current_file[0] = '\0';

    if (s_video_evt == NULL) {
        s_video_evt = xEventGroupCreate();
    }
    if (!s_video_evt) { lv_label_set_text(s_message, "Video worker unavailable"); return; }

    xEventGroupClearBits(s_video_evt,0xffffff);
    atomic_store(&s_scan_ready, false);
    atomic_store(&s_play_pending, false);
    atomic_store(&s_video_error, false);
    atomic_store(&s_finished,false); atomic_store(&s_cancelled,false);
    atomic_store(&s_task_exited, false);
    if (xTaskCreatePinnedToCoreWithCaps(
        video_player_task,
        "video_player_task",
        6 * 1024,
        &s_player,
        4,
        &s_player.play_task_handle,
        0, MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT
    ) != pdPASS) {
        s_player.play_task_handle = NULL;
        atomic_store(&s_task_exited, true);
        ESP_LOGE(TAG, "Video worker allocation failed");
        lv_label_set_text(s_message, "Video worker unavailable");
    }
}







static lv_obj_t *list1;

static void select_video(lv_event_t *event)
{
    if (!s_player.play_task_handle || (xEventGroupGetBits(s_video_evt) & VIDEO_EVT_EXITED) ||
        atomic_exchange(&s_play_pending, true)) return;
    const char *path = lv_event_get_user_data(event);
    atomic_store(&s_cancelled, false);
    atomic_store(&s_finished, false);
    atomic_store(&s_video_error, false);
    lv_label_set_text(s_message, "");
    lv_obj_remove_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
    esp_lv_adapter_refresh_now(s_player.disp);
    esp_lv_adapter_set_dummy_draw(s_player.disp, true);
    if (video_player_play_path(path) != ESP_OK) {
        atomic_store(&s_play_pending, false);
        atomic_store(&s_video_error, true);
        atomic_store(&s_finished, true);
    }
}

static void ui_poll(lv_timer_t *timer)
{
    (void)timer;
    if (atomic_exchange(&s_scan_ready, false)) {
        lv_label_set_text(s_message, s_scan_message);
        for (size_t i = 0; i < s_files.count; ++i) {
            const char *path = s_files.paths[i];
            const char *basename = strrchr(path, '/');
            lv_obj_t *item = lv_list_add_button(list1, LV_SYMBOL_VIDEO, basename ? basename + 1 : path);
            lv_obj_set_style_text_font(item, &lv_font_montserrat_20, 0);
            lv_obj_set_height(item, 54);
            lv_obj_add_event_cb(item, select_video, LV_EVENT_CLICKED, s_files.paths[i]);
        }
    }
    if (atomic_exchange(&s_finished, false)) {
        video_player_stop();
        lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
        if (atomic_exchange(&s_video_error, false))
            lv_label_set_text(s_message, "Cannot play this AVI (MJPEG, max 360 x 360)");
    }
}

static void stop_video(lv_event_t *event)
{
    (void)event;
    video_player_stop();
    lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
}

void video_player_suspend(void)
{
    video_player_stop();
    if (s_player.play_task_handle && s_video_evt) {
        xEventGroupSetBits(s_video_evt, VIDEO_EVT_EXIT);
        if (xEventGroupWaitBits(s_video_evt, VIDEO_EVT_EXITED, pdFALSE, pdTRUE,
                                pdMS_TO_TICKS(5000)) & VIDEO_EVT_EXITED) {
            s_player.play_task_handle = NULL;
        }
    }
    if (s_ui_timer) lv_timer_pause(s_ui_timer);
    if (video_paly_bg) lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
    if (list1) lv_obj_clean(list1);
    media_files_free(&s_files);
    s_scan_message[0] = '\0';
}

void video_player_resume(lv_display_t *disp)
{
    if (s_message) lv_label_set_text(s_message, "Reading /video...");
    if (s_ui_timer) lv_timer_resume(s_ui_timer);
    video_player_start(disp);
}

bool video_player_shutdown(void)
{
    video_player_stop();
    if (s_player.play_task_handle && s_video_evt) {
        xEventGroupSetBits(s_video_evt, VIDEO_EVT_EXIT);
        if (!(xEventGroupWaitBits(s_video_evt, VIDEO_EVT_EXITED, pdFALSE, pdTRUE,
                                  pdMS_TO_TICKS(5000)) & VIDEO_EVT_EXITED))
            return false;
        s_player.play_task_handle = NULL;
    }
    if (s_ui_timer) { lv_timer_delete(s_ui_timer); s_ui_timer = NULL; }
    if (s_root) { lv_obj_delete(s_root); s_root = NULL; }
    list1 = NULL;
    s_message = NULL;
    video_paly_bg = NULL;
    s_player.disp = NULL;
    media_files_free(&s_files);
    s_scan_message[0] = '\0';
    return true;
}

void init_video_ui_screen(lv_obj_t *parent)
{
    lv_obj_t *root = s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_color(root, lv_color_hex(0xf3f6fb), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *title = lv_label_create(root);
    lv_label_set_text(title, "Video");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1d2b42), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 26);
    list1 = lv_list_create(root);
    lv_obj_set_size(list1, 332, 290);
    lv_obj_align(list1, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_set_scroll_dir(list1, LV_DIR_VER);
    s_message = lv_label_create(root);
    lv_obj_set_width(s_message, 332);
    lv_obj_set_style_text_font(s_message, &lv_font_montserrat_18, 0);
    lv_obj_align(s_message, LV_ALIGN_TOP_MID, 0, 365);
    lv_label_set_text(s_message, "Reading /video...");
    lv_obj_t *hint = lv_label_create(root);
    lv_label_set_text(hint, "Swipe up to return");
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x78859a), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);
    video_paly_bg = lv_button_create(root);
    lv_obj_remove_style_all(video_paly_bg);
    lv_obj_set_size(video_paly_bg, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_color(video_paly_bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(video_paly_bg, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(video_paly_bg, stop_video, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(video_paly_bg, LV_OBJ_FLAG_HIDDEN);
    s_ui_timer = lv_timer_create(ui_poll, 50, NULL);
}
