#include <errno.h>
#include <inttypes.h>
#include <sys/lock.h>
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_io_expander_gpio_wrapper.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_codec_dev_defaults.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "sdmmc_cmd.h"
#include "bsp/esp-bsp.h"
#include "bsp_err_check.h"

static const char *TAG = "ESP32-C5-Touch-AMOLED-1.8";

#define BSP_SPI_HOST SPI2_HOST

static esp_lcd_panel_io_handle_t lcd_io_handle = NULL;
BSP_DISPLAY_BUFFER bsp_display = {0};

static SemaphoreHandle_t s_vsync_sem = NULL;
static SemaphoreHandle_t s_trans_done_sem = NULL;
static volatile bool s_te_irq_enabled = false;

static i2c_master_bus_handle_t i2c_handle = NULL;
static bool i2c_initialized = false;
static bool i2c_handle_owned = false;

static bool spi_bus_initialized = false;

static sdmmc_card_t *sd_card = NULL;
static bool sd_spi_bus_initialized = false;
static bool sd_spi_bus_owned = false;
static char sd_mount_point[32] = {0};

#define BSP_SD_INIT_RETRY_COUNT (3)

static esp_io_expander_handle_t io_expander = NULL;
static bool io_expander_owned = false;

static i2s_chan_handle_t i2s_tx_chan = NULL;
static i2s_chan_handle_t i2s_rx_chan = NULL;
static const audio_codec_data_if_t *i2s_data_if = NULL;
static const audio_codec_ctrl_if_t *audio_ctrl_if = NULL;
static const audio_codec_gpio_if_t *audio_gpio_if = NULL;
static const audio_codec_if_t *audio_codec_if = NULL;
static esp_codec_dev_handle_t audio_codec_dev = NULL;

#define BSP_I2S_GPIO_CFG       \
    {                          \
        .mclk = BSP_AUDIO_USE_MCLK ? BSP_I2S_MCLK : GPIO_NUM_NC,  \
        .bclk = BSP_I2S_SCLK,  \
        .ws = BSP_I2S_LCLK,    \
        .dout = BSP_I2S_DOUT,  \
        .din = BSP_I2S_DSIN,   \
        .invert_flags = {      \
            .mclk_inv = false, \
            .bclk_inv = false, \
            .ws_inv = false,   \
        },                     \
    }

/* ════════════════════════════════════════════════════════════════
 *  SPI bus
 * ════════════════════════════════════════════════════════════════ */

static i2s_std_config_t bsp_i2s_duplex_stereo_cfg(uint32_t sample_rate)
{
    i2s_std_config_t cfg = {
        .clk_cfg = {
            .sample_rate_hz = sample_rate,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
#ifdef I2S_HW_VERSION_2
            .ext_clk_freq_hz = 0,
#endif
        },
        .slot_cfg = { 
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = I2S_STD_SLOT_BOTH,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
#ifdef I2S_HW_VERSION_2
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false,
#endif
        },
        .gpio_cfg = BSP_I2S_GPIO_CFG,
    };

    return cfg;
}

static _lock_t board_lock;
static bool board_ready;

static esp_err_t board_init_pins(void)
{
    BSP_ERROR_CHECK_RETURN_ERR(bsp_i2c_init());
    ESP_RETURN_ON_FALSE(bsp_io_expander_init() != NULL, ESP_FAIL, TAG, "init io expander failed");
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_dir(BSP_LCD_RESET, IO_EXPANDER_OUTPUT));
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_dir(BSP_SD_CS, IO_EXPANDER_OUTPUT));
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_dir(BSP_PA_CTRL, IO_EXPANDER_OUTPUT));
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_level(BSP_LCD_RESET, 1));
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_level(BSP_SD_CS, 1));
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_level(BSP_PA_CTRL, 0));
    vTaskDelay(pdMS_TO_TICKS(10));
    return ESP_OK;
}

esp_err_t bsp_board_init(void)
{
    _lock_acquire(&board_lock);
    esp_err_t result = ESP_OK;
    if (!board_ready) {
        result = board_init_pins();
        board_ready = result == ESP_OK;
    }
    _lock_release(&board_lock);
    return result;
}

/* ════════════════════════════════════════════════════════════════
 *  AXP2101 PMU / Battery
 * ════════════════════════════════════════════════════════════════ */

/* Register map per AXP2101 datasheet (cross-checked with XPowersLib) */
#define AXP2101_REG_STATUS1          0x00  /* bit5=VBUS good, bit4=BATFET, bit3=battery connected */
#define AXP2101_REG_STATUS2          0x01  /* [6:5]=0 standby/1 charge/2 discharge; bit3=VBUS inserted (low) */
#define AXP2101_REG_IC_TYPE          0x03  /* fixed 0x4A */
#define AXP2101_REG_ADC_CHANNEL_CTRL 0x30  /* bit4=temp bit3=vsys bit2=vbus bit0=vbat */
#define AXP2101_REG_VBAT_H           0x34  /* 13-bit H5L8, 1 mV/LSB */
#define AXP2101_REG_VBAT_L           0x35
#define AXP2101_REG_VBUS_H           0x38  /* 14-bit H6L8, 1 mV/LSB */
#define AXP2101_REG_VBUS_L           0x39
#define AXP2101_REG_VSYS_H           0x3A  /* 14-bit H6L8, 1 mV/LSB */
#define AXP2101_REG_VSYS_L           0x3B
#define AXP2101_REG_TEMP_H           0x3C  /* 14-bit H6L8, T = 22 + (7274-raw)/20 */
#define AXP2101_REG_TEMP_L           0x3D
#define AXP2101_REG_TS_PIN_CTRL      0x50
#define AXP2101_REG_BAT_DET_CTRL     0x68  /* bit0 = battery detection enable */
#define AXP2101_REG_BAT_PERCENT      0xA4  /* fuel-gauge SOC, direct percent */

#define AXP2101_CHIP_ID              0x4A

static bool pmu_initialized = false;
static i2c_master_dev_handle_t pmu_dev_handle = NULL;

static esp_err_t axp2101_read_reg(uint8_t reg, uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(pmu_dev_handle != NULL, ESP_ERR_INVALID_STATE, TAG, "PMU device not created");
    return i2c_master_transmit_receive(pmu_dev_handle, &reg, 1, data, len, -1);
}

static esp_err_t axp2101_write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = {reg, value};
    ESP_RETURN_ON_FALSE(pmu_dev_handle != NULL, ESP_ERR_INVALID_STATE, TAG, "PMU device not created");
    return i2c_master_transmit(pmu_dev_handle, buf, sizeof(buf), -1);
}

static uint16_t axp2101_read_h6l8(uint8_t hi_reg, uint8_t lo_reg, esp_err_t *err)
{
    uint8_t hi = 0, lo = 0;
    esp_err_t r1 = axp2101_read_reg(hi_reg, &hi, 1);
    esp_err_t r2 = axp2101_read_reg(lo_reg, &lo, 1);
    if (r1 != ESP_OK || r2 != ESP_OK) {
        if (err) *err = (r1 != ESP_OK) ? r1 : r2;
        return 0;
    }
    if (err) *err = ESP_OK;
    return (uint16_t)(((hi & 0x3F) << 8) | lo);
}

static uint16_t axp2101_read_h5l8(uint8_t hi_reg, uint8_t lo_reg, esp_err_t *err)
{
    uint8_t hi = 0, lo = 0;
    esp_err_t r1 = axp2101_read_reg(hi_reg, &hi, 1);
    esp_err_t r2 = axp2101_read_reg(lo_reg, &lo, 1);
    if (r1 != ESP_OK || r2 != ESP_OK) {
        if (err) *err = (r1 != ESP_OK) ? r1 : r2;
        return 0;
    }
    if (err) *err = ESP_OK;
    return (uint16_t)(((hi & 0x1F) << 8) | lo);
}

static _lock_t pmu_init_lock;

static esp_err_t bsp_bat_init_device(void)
{

    /* Create I2C device handle for PMU */
    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BSP_PMU_I2C_ADDRESS,
        .scl_speed_hz = BSP_CONFIG_I2C_CLK_SPEED_HZ,
    };
    BSP_ERROR_CHECK_RETURN_ERR(i2c_master_bus_add_device(i2c_handle, &dev_cfg, &pmu_dev_handle));

    /* Verify chip: IC_TYPE @0x03 must read 0x4A */
    uint8_t chip_id = 0;
    esp_err_t ret = axp2101_read_reg(AXP2101_REG_IC_TYPE, &chip_id, 1);
    if (ret != ESP_OK || chip_id != AXP2101_CHIP_ID) {
        ESP_LOGE(TAG, "AXP2101 not found at 0x%02X (read id=0x%02X, ret=0x%x)",
                 BSP_PMU_I2C_ADDRESS, chip_id, ret);
        ret = ret != ESP_OK ? ret : ESP_ERR_NOT_FOUND;
        goto fail;
    }

    /* Disable TS-pin (NTC) measurement so it does not interfere with charging */
    uint8_t ts = 0;
    if (axp2101_read_reg(AXP2101_REG_TS_PIN_CTRL, &ts, 1) == ESP_OK) {
        axp2101_write_reg(AXP2101_REG_TS_PIN_CTRL, (uint8_t)((ts & 0xF0) | 0x10));
    }

    /* Enable battery detection + required ADC channels: temp/vsys/vbus/vbat */
    ret = axp2101_write_reg(AXP2101_REG_BAT_DET_CTRL, 0x01);
    if (ret != ESP_OK) goto fail;
    ret = axp2101_write_reg(AXP2101_REG_ADC_CHANNEL_CTRL, 0x1D);
    if (ret != ESP_OK) goto fail;

    pmu_initialized = true;
    ESP_LOGI(TAG, "AXP2101 PMU initialized (chip id=0x%02X)", chip_id);
    return ESP_OK;

fail:
    i2c_master_bus_rm_device(pmu_dev_handle);
    pmu_dev_handle = NULL;
    return ret;
}

esp_err_t bsp_bat_init(void)
{
    BSP_ERROR_CHECK_RETURN_ERR(bsp_board_init());
    _lock_acquire(&pmu_init_lock);
    esp_err_t ret = pmu_initialized ? ESP_OK : bsp_bat_init_device();
    _lock_release(&pmu_init_lock);
    return ret;
}

esp_err_t bsp_get_bat_info(bsp_bat_info_t *info)
{
    esp_err_t err;

    ESP_RETURN_ON_FALSE(info != NULL, ESP_ERR_INVALID_ARG, TAG, "invalid info buffer");
    ESP_RETURN_ON_FALSE(pmu_initialized, ESP_ERR_INVALID_STATE, TAG, "PMU not initialized");

    memset(info, 0, sizeof(bsp_bat_info_t));

    /* ── Status registers ───────────────────────────────────────── */
    uint8_t status1 = 0, status2 = 0;
    ESP_RETURN_ON_ERROR(axp2101_read_reg(AXP2101_REG_STATUS1, &status1, 1),
                        TAG, "read STATUS1 failed");
    ESP_RETURN_ON_ERROR(axp2101_read_reg(AXP2101_REG_STATUS2, &status2, 1),
                        TAG, "read STATUS2 failed");

    info->vbus_good     = (status1 >> 5) & 0x01;
    info->battery_exist = (status1 >> 3) & 0x01;
    /* bit3 of STATUS2 is asserted low when VBUS is inserted */
    info->vbus_present  = (((status2 >> 3) & 0x01) == 0) && info->vbus_good;
    info->charging      = ((status2 >> 5) & 0x03) == 0x01;
    info->discharging   = ((status2 >> 5) & 0x03) == 0x02;
    /* AXP2101 provides no charge/discharge current ADC in this register set */
    info->bat_current_ma = 0;

    /* ── Battery voltage (13-bit, 1 mV/LSB) ────────────────────── */
    info->soc_percent = UINT8_MAX;
    if (info->battery_exist) {
        info->vbat_mv = axp2101_read_h5l8(AXP2101_REG_VBAT_H, AXP2101_REG_VBAT_L, &err);
        ESP_RETURN_ON_ERROR(err, TAG, "read VBAT failed");
    }

    /* ── VBUS voltage (14-bit, 1 mV/LSB) ───────────────────────── */
    if (info->vbus_present) {
        info->vbus_mv = axp2101_read_h6l8(AXP2101_REG_VBUS_H, AXP2101_REG_VBUS_L, &err);
        ESP_RETURN_ON_ERROR(err, TAG, "read VBUS failed");
    }

    /* ── Internal die temperature (14-bit) ──────────────────────── */
    uint16_t temp_raw = axp2101_read_h6l8(AXP2101_REG_TEMP_H, AXP2101_REG_TEMP_L, &err);
    ESP_RETURN_ON_ERROR(err, TAG, "read temperature failed");
    if (temp_raw <= 16383) {
        /* T(°C) = 22 + (7274 - raw) / 20 */
        int32_t t = 220 + ((int32_t)7274 - (int32_t)temp_raw) / 2;   /* in 0.1 °C */
        info->temp_c = (uint16_t)(t / 10);
    }

    /* ── Fuel-gauge state of charge (direct percent) ────────────── */
    if (info->battery_exist) {
        uint8_t soc = 0;
        if (axp2101_read_reg(AXP2101_REG_BAT_PERCENT, &soc, 1) == ESP_OK) {
            info->soc_percent = (soc <= 100) ? soc : UINT8_MAX;
        }
    }

    return ESP_OK;
}

/* ════════════════════════════════════════════════════════════════
 *  I2C bus
 * ════════════════════════════════════════════════════════════════ */

esp_err_t bsp_i2c_set_handle(i2c_master_bus_handle_t handle)
{
    ESP_RETURN_ON_FALSE(handle != NULL, ESP_ERR_INVALID_ARG, TAG, "invalid I2C handle");
    i2c_handle = handle;
    i2c_initialized = true;
    i2c_handle_owned = false;
    return ESP_OK;
}

esp_err_t bsp_i2c_init(void)
{
    if (i2c_handle != NULL) {
        i2c_initialized = true;
        return ESP_OK;
    }

    if (i2c_initialized) {
        return ESP_OK;
    }

    const i2c_master_bus_config_t bus_config = {
        .i2c_port = BSP_I2C_NUM,
        .sda_io_num = BSP_I2C_SDA,
        .scl_io_num = BSP_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    BSP_ERROR_CHECK_RETURN_ERR(i2c_new_master_bus(&bus_config, &i2c_handle));
    i2c_initialized = true;
    i2c_handle_owned = true;
    return ESP_OK;
}

esp_err_t bsp_i2c_deinit(void)
{
    if (!i2c_initialized) {
        return ESP_OK;
    }

    if (i2c_handle_owned) {
        BSP_ERROR_CHECK_RETURN_ERR(i2c_del_master_bus(i2c_handle));
    }

    i2c_handle = NULL;
    i2c_initialized = false;
    i2c_handle_owned = false;
    return ESP_OK;
}

i2c_master_bus_handle_t bsp_i2c_get_handle(void)
{
    if (bsp_i2c_init() != ESP_OK) {
        return NULL;
    }
    return i2c_handle;
}

/* ════════════════════════════════════════════════════════════════
 *  Audio
 * ════════════════════════════════════════════════════════════════ */

esp_err_t bsp_audio_poweramp_enable(bool enable)
{
    /* Changing audio volume/power must not reset LCD or SD expander pins. */
    BSP_ERROR_CHECK_RETURN_ERR(bsp_i2c_init());
    ESP_RETURN_ON_FALSE(bsp_io_expander_init() != NULL, ESP_FAIL, TAG, "init io expander failed");
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_dir(BSP_PA_CTRL, IO_EXPANDER_OUTPUT));
    return bsp_io_expander_set_level(BSP_PA_CTRL, (uint8_t)enable);
}

static esp_codec_dev_handle_t bsp_audio_codec_duplex_init(void)
{
    if (audio_codec_dev != NULL) {
        return audio_codec_dev;
    }

    if (i2s_data_if == NULL) {
        if (bsp_audio_init(NULL) != ESP_OK) {
            return NULL;
        }
    }

    audio_codec_i2c_cfg_t i2c_cfg = {
        .port = BSP_I2C_NUM,
        .addr = ES8311_CODEC_DEFAULT_ADDR,
        .bus_handle = i2c_handle,
    };
    audio_ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    ESP_RETURN_ON_FALSE(audio_ctrl_if != NULL, NULL, TAG, "create codec ctrl failed");

    /* Match the reference board's reset sequence before ES8311 setup. */
    uint8_t reset_value = 0x1F;
    if (audio_ctrl_if->write_reg(audio_ctrl_if, 0x00, 1, &reset_value, 1) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "ES8311 software reset failed");
        audio_codec_delete_ctrl_if(audio_ctrl_if);
        audio_ctrl_if = NULL;
        return NULL;
    }
    vTaskDelay(pdMS_TO_TICKS(5));

    audio_gpio_if = audio_codec_new_gpio();
    ESP_RETURN_ON_FALSE(audio_gpio_if != NULL, NULL, TAG, "create codec gpio failed");

    esp_codec_dev_hw_gain_t gain = {
        .pa_voltage = 5.0,
        .codec_dac_voltage = 3.3,
    };

    es8311_codec_cfg_t es8311_cfg = {
        .ctrl_if = audio_ctrl_if,
        .gpio_if = audio_gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH,
        .pa_pin = -1,
        .pa_reverted = false,
        .master_mode = false,
        .use_mclk = BSP_AUDIO_USE_MCLK,
        .digital_mic = false,
        .invert_mclk = false,
        .invert_sclk = false,
        .hw_gain = gain,
        .no_dac_ref = false,
    };
    audio_codec_if = es8311_codec_new(&es8311_cfg);
    ESP_RETURN_ON_FALSE(audio_codec_if != NULL, NULL, TAG, "create es8311 failed");

    esp_codec_dev_cfg_t codec_dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN_OUT,
        .codec_if = audio_codec_if,
        .data_if = i2s_data_if,
    };

    if (bsp_audio_poweramp_enable(true) != ESP_OK) {
        return NULL;
    }
    audio_codec_dev = esp_codec_dev_new(&codec_dev_cfg);
    ESP_RETURN_ON_FALSE(audio_codec_dev != NULL, NULL, TAG, "create codec dev failed");
    return audio_codec_dev;
}

esp_err_t bsp_audio_init(const i2s_std_config_t *i2s_config)
{
    if (i2s_tx_chan != NULL && i2s_rx_chan != NULL) {
        return ESP_OK;
    }

    BSP_ERROR_CHECK_RETURN_ERR(bsp_board_init());

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(BSP_I2S_NUM, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    BSP_ERROR_CHECK_RETURN_ERR(i2s_new_channel(&chan_cfg, &i2s_tx_chan, &i2s_rx_chan));

    const i2s_std_config_t std_cfg_default = bsp_i2s_duplex_stereo_cfg(BSP_AUDIO_OUTPUT_SAMPLE_RATE_HZ);
    const i2s_std_config_t *std_i2s_cfg = (i2s_config != NULL) ? i2s_config : &std_cfg_default;

    if (i2s_tx_chan != NULL) {
        BSP_ERROR_CHECK_RETURN_ERR(i2s_channel_init_std_mode(i2s_tx_chan, std_i2s_cfg));
        BSP_ERROR_CHECK_RETURN_ERR(i2s_channel_enable(i2s_tx_chan));
    }

    if (i2s_rx_chan != NULL) {
        BSP_ERROR_CHECK_RETURN_ERR(i2s_channel_init_std_mode(i2s_rx_chan, std_i2s_cfg));
        BSP_ERROR_CHECK_RETURN_ERR(i2s_channel_enable(i2s_rx_chan));
    }

    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = BSP_I2S_NUM,
        .tx_handle = i2s_tx_chan,
        .rx_handle = i2s_rx_chan,
    };
    i2s_data_if = audio_codec_new_i2s_data(&i2s_cfg);
    ESP_RETURN_ON_FALSE(i2s_data_if != NULL, ESP_FAIL, TAG, "create i2s data if failed");

    return ESP_OK;
}

esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void)
{
    return bsp_audio_codec_duplex_init();
}

esp_codec_dev_handle_t bsp_audio_codec_microphone_init(void)
{
    return bsp_audio_codec_duplex_init();
}

/* ════════════════════════════════════════════════════════════════
 *  LCD & touch display
 * ════════════════════════════════════════════════════════════════ */

static void IRAM_ATTR s_tear_isr_handler(void *arg)
{
    if (s_te_irq_enabled && s_vsync_sem != NULL) {
        BaseType_t high_task_wakeup = pdFALSE;
        xSemaphoreGiveFromISR(s_vsync_sem, &high_task_wakeup);
        if (high_task_wakeup == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
}

esp_err_t bsp_display_wait_vsync(uint32_t timeout_ms)
{
    if (!s_te_irq_enabled || s_vsync_sem == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Drain any stale signal before waiting */
    while (xSemaphoreTake(s_vsync_sem, 0) == pdTRUE) {
    }
    uint32_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    if (xSemaphoreTake(s_vsync_sem, ticks) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

esp_err_t bsp_audio_i2s_read(void *data, size_t size, size_t *read, uint32_t timeout_ms)
{
    if (!i2s_rx_chan) return ESP_ERR_INVALID_STATE;
    return i2s_channel_read(i2s_rx_chan, data, size, read, timeout_ms);
}

esp_err_t bsp_audio_i2s_write(const void *data, size_t size, size_t *written, uint32_t timeout_ms)
{
    if (!i2s_tx_chan) return ESP_ERR_INVALID_STATE;
    return i2s_channel_write(i2s_tx_chan, data, size, written, timeout_ms);
}

static bool IRAM_ATTR s_panel_trans_done_cb(esp_lcd_panel_io_handle_t panel_io,
                                            esp_lcd_panel_io_event_data_t *edata,
                                            void *user_ctx)
{
    if (s_trans_done_sem != NULL) {
        BaseType_t high_task_wakeup = pdFALSE;
        xSemaphoreGiveFromISR(s_trans_done_sem, &high_task_wakeup);
        if (high_task_wakeup == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
    return false;
}

esp_err_t bsp_display_wait_trans_done(uint32_t timeout_ms)
{
    if (s_trans_done_sem == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    if (xSemaphoreTake(s_trans_done_sem, ticks) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

static const co5300_lcd_init_cmd_t lcd_init_cmds[] = {
    /* Let the panel wake up before configuring the display and its TE output. */
    {0x11, NULL, 0, 120},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x36, (uint8_t[]){0x00}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x29, NULL, 0, 10},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},   /* TE on, V-blanking only (one pulse/frame) */
};

esp_err_t bsp_display_init(void)
{
    return bsp_display_init_with_pclk(40 * 1000 * 1000);
}

esp_err_t bsp_display_init_with_pclk(uint32_t pclk_hz)
{
    return bsp_display_init_panel(pclk_hz, NULL);
}

esp_err_t bsp_display_init_panel(uint32_t pclk_hz, esp_lcd_panel_io_handle_t *adapter_io)
{
    BSP_ERROR_CHECK_RETURN_ERR(bsp_board_init());
    if (bsp_display.panel_handle != NULL) {
        if (adapter_io && !s_trans_done_sem) {
            *adapter_io = lcd_io_handle;
            return ESP_OK;
        }
        return !adapter_io && bsp_display.front_buffer && bsp_display.back_buffer
            ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    const size_t frame_buffer_size =
        BSP_LCD_H_RES * BSP_LCD_V_RES * (BSP_LCD_BITS_PER_PIXEL / 8);
    uint16_t *front_buffer = NULL;
    uint16_t *back_buffer = NULL;

    if (!spi_bus_initialized) {
        const spi_bus_config_t bus_config = CO5300_PANEL_BUS_QSPI_CONFIG(
            BSP_LCD_PCLK, BSP_LCD_DATA0, BSP_LCD_DATA1, BSP_LCD_DATA2, BSP_LCD_DATA3,
            BSP_LCD_MAX_TRANSFER_BYTES);

        esp_err_t ret = spi_bus_initialize(BSP_SPI_HOST, &bus_config, SPI_DMA_CH_AUTO);
        if (ret == ESP_OK || ret == ESP_ERR_INVALID_STATE) {
            spi_bus_initialized = true;
        } else {
            return ret;
        }
    }

    if (!adapter_io && !s_trans_done_sem) {
        s_trans_done_sem = xSemaphoreCreateCounting(16, 0);
        if (!s_trans_done_sem) return ESP_ERR_NO_MEM;
    }

    esp_lcd_panel_io_spi_config_t io_config =
        CO5300_PANEL_IO_QSPI_CONFIG(BSP_LCD_CS, adapter_io ? NULL : s_panel_trans_done_cb, NULL);
    io_config.pclk_hz = pclk_hz;

    if (lcd_io_handle == NULL) {
        BSP_ERROR_CHECK_RETURN_ERR(esp_lcd_new_panel_io_spi(BSP_SPI_HOST, &io_config, &lcd_io_handle));
    }

    co5300_vendor_config_t vendor_config = {
        .init_cmds = lcd_init_cmds,
        .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(lcd_init_cmds[0]),
        .flags = {
            .use_qspi_interface = 1,
        },
    };

    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = GPIO_NUM_NC,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = BSP_LCD_BITS_PER_PIXEL,
        .vendor_config = &vendor_config,
    };

    if (bsp_display.panel_handle == NULL) {
        BSP_ERROR_CHECK_RETURN_ERR(esp_lcd_new_panel_co5300(lcd_io_handle, &panel_config, &bsp_display.panel_handle));
        BSP_ERROR_CHECK_RETURN_ERR(esp_lcd_panel_reset(bsp_display.panel_handle));
        /* The CO5300 driver schedules 80 ms after SWRESET; allow 200 ms total. */
        vTaskDelay(pdMS_TO_TICKS(120));
        BSP_ERROR_CHECK_RETURN_ERR(esp_lcd_panel_init(bsp_display.panel_handle));
        BSP_ERROR_CHECK_RETURN_ERR(esp_lcd_panel_set_gap(
            bsp_display.panel_handle,
            BSP_DISPLAY_PANEL_X_GAP,
            0));
    }

    if (adapter_io) {
        *adapter_io = lcd_io_handle;
        return ESP_OK;
    }

    front_buffer = heap_caps_malloc(frame_buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (front_buffer == NULL) {
        ESP_LOGE(TAG, "front buffer allocation failed");
        return ESP_ERR_NO_MEM;
    }

    back_buffer = heap_caps_malloc(frame_buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (back_buffer == NULL) {
        heap_caps_free(front_buffer);
        ESP_LOGE(TAG, "back buffer allocation failed");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Use full-frame double buffer");
    bsp_display.front_buffer = front_buffer;
    bsp_display.back_buffer = back_buffer;

    /* Configure TE (Tearing Effect) GPIO for vsync synchronization */
    s_vsync_sem = xSemaphoreCreateBinary();
    if (s_vsync_sem == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const gpio_config_t te_gpio_cfg = {
        .pin_bit_mask = (1ULL << BSP_LCD_TE),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    BSP_ERROR_CHECK_RETURN_ERR(gpio_config(&te_gpio_cfg));

    /* Install the GPIO ISR service once (ESP_ERR_INVALID_STATE = already installed) */
    esp_err_t isr_ret = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (isr_ret != ESP_OK && isr_ret != ESP_ERR_INVALID_STATE) {
        return isr_ret;
    }
    BSP_ERROR_CHECK_RETURN_ERR(gpio_isr_handler_add(
        BSP_LCD_TE, s_tear_isr_handler, NULL));
    s_te_irq_enabled = true;

    /* Drain trans-done events generated by the init command sequence */
    while (xSemaphoreTake(s_trans_done_sem, 0) == pdTRUE) {
    }

    /* Wait for the first vsync to confirm TE signal is alive */
    esp_err_t vsync_ret = bsp_display_wait_vsync(100);
    if (vsync_ret == ESP_OK) {
        ESP_LOGI(TAG, "TE signal detected on GPIO%d, vsync ready", BSP_LCD_TE);
    } else {
        ESP_LOGW(TAG, "TE signal not detected on GPIO%d (0x%x), tearing prevention inactive",
                 BSP_LCD_TE, vsync_ret);
        s_te_irq_enabled = false;
    }

    return ESP_OK;
}

esp_err_t bsp_touch_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

/* ════════════════════════════════════════════════════════════════
 *  EXIO
 * ════════════════════════════════════════════════════════════════ */

esp_err_t bsp_io_expander_set_handle(esp_io_expander_handle_t handle)
{
    ESP_RETURN_ON_FALSE(handle != NULL, ESP_ERR_INVALID_ARG, TAG, "invalid IO expander handle");

    io_expander = handle;
    io_expander_owned = false;
    return ESP_OK;
}

esp_io_expander_handle_t bsp_io_expander_init(void)
{
    if (io_expander != NULL) {
        return io_expander;
    }

    if (esp_io_expander_new_i2c_tca9554(
            i2c_handle,
            BSP_IO_EXPANDER_I2C_ADDRESS,
            &io_expander) != ESP_OK) {
        return NULL;
    }

    io_expander_owned = true;

#if CONFIG_IO_EXPANDER_ENABLE_GPIO_API_WRAPPER
    esp_io_expander_gpio_wrapper_append_handler(io_expander, BSP_EXIO_BASE);
#endif

    return io_expander;
}

/* Protect each expander read/modify/write, including SD CS calls from the
 * GPIO wrapper. An overlapping PA change must not write a stale CS bit. */
static _lock_t expander_lock;

esp_err_t __real_esp_io_expander_set_level(esp_io_expander_handle_t, uint32_t, uint8_t);
esp_err_t __real_esp_io_expander_set_dir(esp_io_expander_handle_t, uint32_t, esp_io_expander_dir_t);

esp_err_t __wrap_esp_io_expander_set_level(esp_io_expander_handle_t handle, uint32_t mask, uint8_t level)
{
    _lock_acquire(&expander_lock);
    esp_err_t ret = __real_esp_io_expander_set_level(handle, mask, level);
    _lock_release(&expander_lock);
    return ret;
}

esp_err_t __wrap_esp_io_expander_set_dir(esp_io_expander_handle_t handle, uint32_t mask, esp_io_expander_dir_t dir)
{
    _lock_acquire(&expander_lock);
    esp_err_t ret = __real_esp_io_expander_set_dir(handle, mask, dir);
    _lock_release(&expander_lock);
    return ret;
}

esp_err_t bsp_io_expander_set_dir(uint8_t pin, uint8_t dir)
{
    return esp_io_expander_set_dir(io_expander, pin, dir);
}

esp_err_t bsp_io_expander_set_level(uint8_t pin, uint8_t level)
{
    return esp_io_expander_set_level(io_expander, pin, level);
}

esp_err_t bsp_io_expander_get_level(uint8_t pin, uint8_t *level)
{
    uint32_t level_mask = 0;

    ESP_RETURN_ON_FALSE(level != NULL, ESP_ERR_INVALID_ARG, TAG, "invalid IO expander level buffer");
    BSP_ERROR_CHECK_RETURN_ERR(esp_io_expander_get_level(io_expander, pin, &level_mask));
    *level = (uint8_t)(level_mask ? 1U : 0U);
    return ESP_OK;
}

/* ════════════════════════════════════════════════════════════════
 *  SD card
 * ════════════════════════════════════════════════════════════════ */

esp_err_t bsp_sdcard_init(const char *mount_point)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    const esp_vfs_fat_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    ESP_RETURN_ON_FALSE(mount_point != NULL, ESP_ERR_INVALID_ARG, TAG, "invalid mount point");

    if (sd_card != NULL) {
        return ESP_OK;
    }

    BSP_ERROR_CHECK_RETURN_ERR(bsp_board_init());
    BSP_ERROR_CHECK_RETURN_ERR(bsp_io_expander_set_level(BSP_SD_CS, 1));

    if (!sd_spi_bus_initialized) {
        const spi_bus_config_t bus_config = {
            .mosi_io_num = BSP_SD_MOSI,
            .miso_io_num = BSP_SD_MISO,
            .sclk_io_num = BSP_SD_CLK,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 4 * 1024,
        };
        esp_err_t ret = spi_bus_initialize(BSP_SPI_HOST, &bus_config, SPI_DMA_CH_AUTO);
        ESP_LOGI(TAG, "spi_bus_initialize ret=0x%x", ret);
        if (ret == ESP_OK) {
            sd_spi_bus_initialized = true;
            sd_spi_bus_owned = true;
        } else if (ret == ESP_ERR_INVALID_STATE) {
            ESP_LOGI(TAG, "Reuse existing SPI bus for SD card on SPI%d", BSP_SPI_HOST + 1);
            sd_spi_bus_initialized = true;
            sd_spi_bus_owned = false;
        } else {
            BSP_ERROR_CHECK_RETURN_ERR(ret);
        }
    }

    host.slot = BSP_SPI_HOST;
    host.max_freq_khz = CONFIG_BSP_SDSPI_MAX_FREQ_KHZ;
    slot_config.host_id = BSP_SPI_HOST;
    slot_config.gpio_cs = BSP_SD_CS_GPIO;

    esp_err_t mount_ret = ESP_FAIL;
    for (int attempt = 1; attempt <= BSP_SD_INIT_RETRY_COUNT; ++attempt) {
        mount_ret = esp_vfs_fat_sdspi_mount(mount_point, &host, &slot_config, &mount_config, &sd_card);
        if (mount_ret == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "SD card probe %d/%d failed (0x%x)", attempt,
                 BSP_SD_INIT_RETRY_COUNT, mount_ret);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    BSP_ERROR_CHECK_RETURN_ERR(mount_ret);

    strncpy(sd_mount_point, mount_point, sizeof(sd_mount_point) - 1);
    sd_mount_point[sizeof(sd_mount_point) - 1] = '\0';

    sdmmc_card_print_info(stdout, sd_card);
    ESP_LOGI(TAG, "SD card mounted at %s, clock %" PRIu32 " kHz", sd_mount_point, sd_card->max_freq_khz);
    return ESP_OK;
}

esp_err_t bsp_sdcard_deinit(const char *mount_point)
{
    const char *unmount_path = mount_point;

    if (sd_card == NULL) {
        return ESP_OK;
    }

    if (unmount_path == NULL || unmount_path[0] == '\0') {
        unmount_path = sd_mount_point;
    }

    ESP_RETURN_ON_FALSE(unmount_path != NULL && unmount_path[0] != '\0', ESP_ERR_INVALID_ARG, TAG, "invalid unmount path");

    BSP_ERROR_CHECK_RETURN_ERR(esp_vfs_fat_sdcard_unmount(unmount_path, sd_card));
    sd_card = NULL;
    sd_mount_point[0] = '\0';

    if (sd_spi_bus_initialized && sd_spi_bus_owned) {
        BSP_ERROR_CHECK_RETURN_ERR(spi_bus_free(BSP_SPI_HOST));
    }
    sd_spi_bus_initialized = false;
    sd_spi_bus_owned = false;

    return ESP_OK;
}
