#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"
#include "driver/i2c_master.h"
#include "bsp/esp-bsp.h"
#include "esp_board_manager.h"
#include "gen_board_device_custom.h"
#include "RTC_Test.h"

/* ── PCF85063 register map ────────────────────────────────────────── */
#define PCF85063_REG_CTRL1    0x00
#define PCF85063_REG_SECONDS  0x04
#define PCF85063_REG_MINUTES  0x05
#define PCF85063_REG_HOURS    0x06
#define PCF85063_REG_DAYS     0x07
#define PCF85063_REG_WEEKDAYS 0x08
#define PCF85063_REG_MONTHS   0x09
#define PCF85063_REG_YEARS    0x0A

static const char *TAG = "RTC_Test";

typedef struct {
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  weekday;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
} rtc_info_t;

static i2c_master_dev_handle_t rtc_i2c_dev = NULL;

static esp_err_t rtc_read_regs(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(rtc_i2c_dev, &reg, 1, buf, len, 100);
}

static esp_err_t rtc_write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t write_buf[2] = {reg, value};
    return i2c_master_transmit(rtc_i2c_dev, write_buf, sizeof(write_buf), 100);
}

static uint8_t bcd_to_dec(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) & 0x0F) * 10 + (bcd & 0x0F));
}

static esp_err_t rtc_init(void)
{
    if (rtc_i2c_dev != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    ESP_RETURN_ON_FALSE(bus != NULL, ESP_FAIL, TAG, "I2C bus unavailable");

    void *device_config = NULL;
    ESP_RETURN_ON_ERROR(esp_board_manager_get_device_config("rtc_pcf85063", &device_config),
                        TAG, "get board device configuration");
    const dev_custom_rtc_pcf85063_config_t *board_config = device_config;

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = board_config->address,
        .scl_speed_hz = BSP_CONFIG_I2C_CLK_SPEED_HZ,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dev_cfg, &rtc_i2c_dev),
                        TAG, "add PCF85063 device failed");

    /* Clear STOP / EXT_TEST bits in CTRL1 to make sure the clock runs */
    ESP_RETURN_ON_ERROR(rtc_write_reg(PCF85063_REG_CTRL1, 0x00), TAG, "CTRL1");
    return ESP_OK;
}

static esp_err_t rtc_get_info(rtc_info_t *time)
{
    ESP_RETURN_ON_FALSE(time != NULL, ESP_ERR_INVALID_ARG, TAG, "null time");

    uint8_t regs[7] = {0};
    ESP_RETURN_ON_ERROR(rtc_read_regs(PCF85063_REG_SECONDS, regs, sizeof(regs)),
                        TAG, "read calendar");

    time->second  = bcd_to_dec(regs[0] & 0x7F);   /* bit7 = VL */
    time->minute  = bcd_to_dec(regs[1] & 0x7F);
    time->hour    = bcd_to_dec(regs[2] & 0x3F);
    time->day     = bcd_to_dec(regs[3] & 0x3F);
    time->weekday = bcd_to_dec(regs[4] & 0x07);
    time->month   = bcd_to_dec(regs[5] & 0x1F);
    time->year    = (uint16_t)(2000 + bcd_to_dec(regs[6] & 0xFF));
    return ESP_OK;
}

void rtc_device_run(void)
{
    ESP_ERROR_CHECK(bsp_board_init());
    ESP_ERROR_CHECK(rtc_init());

    while (true) {
        rtc_info_t rtc = {0};
        esp_err_t ret = rtc_get_info(&rtc);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "PCF85063 read failed: %s", esp_err_to_name(ret));
        } else {
            ESP_LOGI(TAG, "PCF85063 time: %04u-%02u-%02u weekday=%u %02u:%02u:%02u",
                     rtc.year, rtc.month, rtc.day, rtc.weekday,
                     rtc.hour, rtc.minute, rtc.second);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
