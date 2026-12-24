#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_codec_dev.h"
#include "esp_io_expander_tca9554.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "sdmmc_cmd.h"
#include "bsp/config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── I2C bus pins ───────────────────────────────────────────────── */
#define BSP_I2C_NUM BSP_CONFIG_I2C_NUM
#define BSP_I2C_SCL GPIO_NUM_9
#define BSP_I2C_SDA GPIO_NUM_8


/* ── Audio pins ─────────────────────────────────────────────────── */
#define BSP_I2S_NUM BSP_CONFIG_I2S_NUM
#define BSP_I2S_DOUT GPIO_NUM_26
#define BSP_I2S_LCLK GPIO_NUM_24
#define BSP_I2S_SCLK GPIO_NUM_25
#define BSP_I2S_DSIN GPIO_NUM_23
#define BSP_I2S_MCLK GPIO_NUM_27

/* ── SD card pins ───────────────────────────────────────────────── */
#define BSP_SD_MISO GPIO_NUM_2
#define BSP_SD_CLK GPIO_NUM_6
#define BSP_SD_MOSI GPIO_NUM_7

/* ── LCD display pins ───────────────────────────────────────────── */
#define BSP_LCD_PCLK GPIO_NUM_6
#define BSP_LCD_CS GPIO_NUM_10
#define BSP_LCD_TE GPIO_NUM_1
#define BSP_LCD_DATA0 GPIO_NUM_7
#define BSP_LCD_DATA1 GPIO_NUM_2
#define BSP_LCD_DATA2 GPIO_NUM_5
#define BSP_LCD_DATA3 GPIO_NUM_4

/* ── IO expander pin mapping ────────────────────────────────────── */
#define BSP_EXIO_BASE GPIO_NUM_MAX
#define BSP_LCD_RESET IO_EXPANDER_PIN_NUM_1
#define BSP_SD_CS IO_EXPANDER_PIN_NUM_2
#define BSP_PA_CTRL IO_EXPANDER_PIN_NUM_3
#define BSP_QMI_INT IO_EXPANDER_PIN_NUM_6

#define BSP_LCD_RESET_GPIO ((gpio_num_t)(BSP_EXIO_BASE + 1))
#define BSP_SD_CS_GPIO ((gpio_num_t)(BSP_EXIO_BASE + 2))
#define BSP_PA_CTRL_GPIO ((gpio_num_t)(BSP_EXIO_BASE + 3))
#define BSP_QMI_INT_GPIO ((gpio_num_t)(BSP_EXIO_BASE + 6))

esp_err_t bsp_board_init(void);

esp_err_t bsp_i2c_set_handle(i2c_master_bus_handle_t handle);
esp_err_t bsp_i2c_init(void);
esp_err_t bsp_i2c_deinit(void);
i2c_master_bus_handle_t bsp_i2c_get_handle(void);

/* ── IO expander ────────────────────────────────────────────────── */

esp_err_t bsp_io_expander_set_handle(esp_io_expander_handle_t handle);
esp_io_expander_handle_t bsp_io_expander_init(void);
esp_err_t bsp_io_expander_set_dir(uint8_t pin, uint8_t dir);
esp_err_t bsp_io_expander_set_level(uint8_t pin, uint8_t level);
esp_err_t bsp_io_expander_get_level(uint8_t pin, uint8_t *level);

/* ── SD card ─────────────────────────────────────────────────────── */

esp_err_t bsp_sdcard_init(const char *mount_point);
esp_err_t bsp_sdcard_deinit(const char *mount_point);
esp_err_t bsp_touch_init(void);

/* ── Audio ──────────────────────────────────────────────────────── */

esp_err_t bsp_audio_init(const i2s_std_config_t *i2s_config);
esp_err_t bsp_audio_poweramp_enable(bool enable);
esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void);
esp_codec_dev_handle_t bsp_audio_codec_microphone_init(void);

/* ── Display RGB colorbar (BSP_FEATURE_DISPLAY_COLORBAR) ────────── */

typedef struct {
    esp_lcd_panel_handle_t panel_handle;
    uint16_t *front_buffer;
    uint16_t *back_buffer;
} BSP_DISPLAY_BUFFER;

extern BSP_DISPLAY_BUFFER bsp_display;

esp_err_t bsp_display_init(void);

/** Initialize the display using the requested QSPI clock frequency in Hz. */
esp_err_t bsp_display_init_with_pclk(uint32_t pclk_hz);

/** Initialize the panel without frame buffers. The caller owns the IO completion callback. */
esp_err_t bsp_display_init_panel(uint32_t pclk_hz, esp_lcd_panel_io_handle_t *adapter_io);
esp_err_t bsp_audio_i2s_read(void *data, size_t size, size_t *read, uint32_t timeout_ms);
esp_err_t bsp_audio_i2s_write(const void *data, size_t size, size_t *written, uint32_t timeout_ms);

/**
 * @brief Wait for the next vsync (TE) signal from the display.
 *
 * Blocks the calling task until the CO5300 asserts the TE (Tearing Effect)
 * pin, signalling a vertical blanking period.  Use this to swap the
 * front/back buffers without tearing.
 *
 * @param[in] timeout_ms  Maximum wait in milliseconds (0 = wait forever).
 * @return ESP_OK on success, ESP_ERR_TIMEOUT if no signal within timeout,
 *         ESP_ERR_INVALID_STATE if TE interrupt was not initialised.
 */
esp_err_t bsp_display_wait_vsync(uint32_t timeout_ms);

/**
 * @brief Wait for one queued SPI color transaction to finish.
 *
 * Each chunk submitted via esp_lcd_panel_draw_bitmap() produces one
 * "trans done" event after the DMA transfer completes.  Call this once
 * per submitted chunk before reusing or rewriting the source buffer.
 *
 * @param[in] timeout_ms  Maximum wait in milliseconds (0 = wait forever).
 * @return ESP_OK on success, ESP_ERR_TIMEOUT on timeout,
 *         ESP_ERR_INVALID_STATE if not initialised.
 */
esp_err_t bsp_display_wait_trans_done(uint32_t timeout_ms);

/* ── Battery (AXP2101 PMU) ──────────────────────────────────────── */

#define BSP_PMU_I2C_ADDRESS     (0x34)

typedef struct {
    uint16_t vbat_mv;       // Battery voltage (mV)
    int16_t  bat_current_ma; // AXP2101 has no current ADC; always 0 (reserved field)
    uint16_t vbus_mv;       // VBUS voltage (mV)
    uint16_t temp_c;        // Chip internal temperature (degC)
    uint8_t  soc_percent;   // Fuel-gauge percentage, or UINT8_MAX when unavailable
    bool     charging;      // Currently charging
    bool     discharging;   // Currently discharging
    bool     vbus_present;  // VBUS present
    bool     vbus_good;     // VBUS signal good
    bool     battery_exist; // Battery connected
} bsp_bat_info_t;

esp_err_t bsp_bat_init(void);
esp_err_t bsp_get_bat_info(bsp_bat_info_t *info);

#ifdef __cplusplus
}
#endif
