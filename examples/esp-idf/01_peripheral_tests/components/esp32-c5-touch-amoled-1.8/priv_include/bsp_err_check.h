#pragma once

#include "sdkconfig.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#ifdef CONFIG_BSP_ERROR_CHECK

#define BSP_ERROR_CHECK_RETURN_ERR(x) \
    ESP_RETURN_ON_ERROR((x), TAG, #x " failed")

#else

#define BSP_ERROR_CHECK_RETURN_ERR(x) do { \
    esp_err_t err_rc_ = (x);              \
    if (err_rc_ != ESP_OK) {              \
        return err_rc_;                   \
    }                                     \
} while (0)

#endif

#define BSP_ERROR_CHECK_RETURN_NULL(x) do { \
    esp_err_t err_rc_ = (x);                \
    if (err_rc_ != ESP_OK) {                \
        return NULL;                         \
    }                                        \
} while (0)


/* Memory info print */
#ifdef CONFIG_BSP_MEMORY_INFO

#define BSP_LOG_MEMORY_INFO(frame_buffer_size) do {                         \
    ESP_LOGI(TAG, "Display double-buffer validation mode");                 \
    ESP_LOGI(TAG, "frame_bytes=%u", (unsigned)(frame_buffer_size));          \
    ESP_LOGI(TAG, "transfer_bytes=%u", (unsigned)BSP_LCD_MAX_TRANSFER_BYTES); \
    ESP_LOGI(TAG, "spiram free=%u largest=%u",                               \
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),          \
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)); \
    ESP_LOGI(TAG, "dma free=%u largest=%u",                                  \
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),              \
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));    \
} while (0)

#else

#define BSP_LOG_MEMORY_INFO(frame_buffer_size) do { \
    (void)(frame_buffer_size);                      \
} while (0)

#endif