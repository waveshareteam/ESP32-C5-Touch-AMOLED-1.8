// ESP32-C5 Touch AMOLED 1.8 | CO5300 QSPI + CST816-compatible touch
#include <lvgl.h>
#include <Arduino.h>
#include <Wire.h>
#include <string.h>

/* Note: do NOT wrap these IDF headers in extern "C" -- they carry their own
   __cplusplus guards, and a nested wrap would push the C++ overloads of
   esp_lcd_io_i2c.h into C linkage, causing conflicting declarations */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_co5300.h"

/* ── Pins / panel parameters (identical to BSP config.h) ────────── */
#define IIC_SDA            8
#define IIC_SCL            9
#define LCD_CS             10
#define LCD_SCLK           6
#define LCD_SDIO0          7
#define LCD_SDIO1          2
#define LCD_SDIO2          5
#define LCD_SDIO3          4
#define LCD_TE_PIN         1

#define LCD_WIDTH          368
#define LCD_HEIGHT         448
#define LCD_BPP            16
#define LCD_COL_OFFSET     0x10
/* One frame = 329728 bytes; single-transaction limit is 1.5x frame width =
   336 lines, so a full frame needs only 2 chunks */
#define LCD_MAX_TRANSFER   (LCD_WIDTH * LCD_HEIGHT * 3 / 2)

/* ── TCA9554 IO expander (I2C 0x20): only used for LCD hard reset ── */
#define TCA9554_ADDR       0x20
#define EXP_PIN_LCD_RST    1

static void haltTest(const char *reason)
{
    Serial.println(reason);
    while (true) delay(1000);
}

class Tca9554 {
public:
    bool begin(TwoWire &w) {
        _w = &w;
        // Preload P1 reset high, P2 SD deselected, P3 amplifier off.
        uint8_t out = readReg(0x01);
        uint8_t cfg = readReg(0x03);
        return writeReg(0x01, (out | 0x06) & ~0x08) == 0 &&
               writeReg(0x03, cfg & ~0x0E) == 0;
    }
    void pinOutput(uint8_t pin, uint8_t level) {
        uint8_t out = readReg(0x01);
        if (level) out |=  (1 << pin);
        else       out &= ~(1 << pin);
        if (writeReg(0x01, out)) haltTest("TCA9554 write failed");
    }
private:
    TwoWire *_w;
    uint8_t readReg(uint8_t reg) {
        _w->beginTransmission(TCA9554_ADDR);
        _w->write(reg);
        if (_w->endTransmission(false) != 0 || _w->requestFrom(TCA9554_ADDR, (uint8_t)1) != 1)
            haltTest("TCA9554 read failed");
        return _w->read();
    }
    uint8_t writeReg(uint8_t reg, uint8_t val) {
        _w->beginTransmission(TCA9554_ADDR);
        _w->write(reg);
        _w->write(val);
        return _w->endTransmission();
    }
};

static Tca9554 ioExp;

/* ── Official-path handles and sync primitives (mirrors the BSP) ── */
static esp_lcd_panel_io_handle_t s_lcd_io   = NULL;
static esp_lcd_panel_handle_t    s_panel    = NULL;
static SemaphoreHandle_t s_xferSem;

static bool IRAM_ATTR panelXferDoneCb(esp_lcd_panel_io_handle_t,
                                      esp_lcd_panel_io_event_data_t *, void *)
{
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(s_xferSem, &wake);
    return wake == pdTRUE;
}

/* ── Panel init commands (entry-for-entry identical to BSP lcd_init_cmds[]) ── */
static const uint8_t kCmdFE[] = {0x00};
static const uint8_t kCmdC4[] = {0x80};
static const uint8_t kCmd3A[] = {0x55};
static const uint8_t kCmd35[] = {0x00};                 // TE on, V-blanking only
static const uint8_t kCmd53[] = {0x20};
static const uint8_t kCmd51[] = {0xFF};
static const uint8_t kCmd63[] = {0xFF};
static const uint8_t kCmd2A[] = {0x00, 0x00, 0x01, 0x6F}; // CASET 0..367
static const uint8_t kCmd2B[] = {0x00, 0x00, 0x01, 0xBF}; // RASET 0..447

static const co5300_lcd_init_cmd_t lcdInitCmds[] = {
    {0xFE, kCmdFE, sizeof(kCmdFE), 0},
    {0xC4, kCmdC4, sizeof(kCmdC4), 0},
    {0x3A, kCmd3A, sizeof(kCmd3A), 0},
    {0x35, kCmd35, sizeof(kCmd35), 0},
    {0x53, kCmd53, sizeof(kCmd53), 0},
    {0x51, kCmd51, sizeof(kCmd51), 0},
    {0x63, kCmd63, sizeof(kCmd63), 0},
    {0x2A, kCmd2A, sizeof(kCmd2A), 0},
    {0x2B, kCmd2B, sizeof(kCmd2B), 0},
    {0x11, NULL,  0, 100},                              // SLPOUT
    {0x29, NULL,  0, 0},                                // DISPON
};

static void lcdHardwareReset()
{
    ioExp.pinOutput(EXP_PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    ioExp.pinOutput(EXP_PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
}

/* ── Display init: QSPI panel only ── */
static bool displayInit()
{
    /* 1. QSPI bus, single-transaction limit of 336 lines (DMA).
       The CO5300_PANEL_BUS_QSPI_CONFIG macro is not used: this file is
       C++, and the macro's designated-initializer order (sclk before
       data0) does not match the spi_bus_config_t declaration order
       (data0/1 unions before sclk), which is an error under C++ */
    spi_bus_config_t busCfg = {};
    busCfg.data0_io_num   = LCD_SDIO0;
    busCfg.data1_io_num   = LCD_SDIO1;
    busCfg.sclk_io_num    = LCD_SCLK;
    busCfg.data2_io_num   = LCD_SDIO2;
    busCfg.data3_io_num   = LCD_SDIO3;
    busCfg.max_transfer_sz = LCD_MAX_TRANSFER;
    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &busCfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        Serial.printf("spi_bus_initialize failed 0x%x\n", ret);
        return false;
    }

    s_xferSem = xSemaphoreCreateBinary();
    if (!s_xferSem) return false;

    /* 3. esp_lcd QSPI panel IO: 40MHz / queue depth 10 / quad_mode, same as BSP */
    esp_lcd_panel_io_spi_config_t ioCfg =
        CO5300_PANEL_IO_QSPI_CONFIG(LCD_CS, panelXferDoneCb, NULL);
    if (esp_lcd_new_panel_io_spi(SPI2_HOST, &ioCfg, &s_lcd_io) != ESP_OK) {
        Serial.println("esp_lcd_new_panel_io_spi failed");
        return false;
    }

    /* 4. CO5300 panel (QSPI) with custom init command sequence */
    co5300_vendor_config_t vendorCfg = {};
    vendorCfg.init_cmds = lcdInitCmds;
    vendorCfg.init_cmds_size = sizeof(lcdInitCmds) / sizeof(lcdInitCmds[0]);
    vendorCfg.flags.use_qspi_interface = 1;

    esp_lcd_panel_dev_config_t panelCfg = {};
    panelCfg.reset_gpio_num = GPIO_NUM_NC;          // reset already done via TCA9554
    panelCfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    panelCfg.bits_per_pixel = LCD_BPP;
    panelCfg.vendor_config = &vendorCfg;

    if (esp_lcd_new_panel_co5300(s_lcd_io, &panelCfg, &s_panel) != ESP_OK ||
        esp_lcd_panel_init(s_panel) != ESP_OK ||
        esp_lcd_panel_set_gap(s_panel, LCD_COL_OFFSET, 0) != ESP_OK ||
        esp_lcd_panel_disp_on_off(s_panel, true) != ESP_OK) {
        Serial.println("CO5300 panel init failed");
        return false;
    }

    return true;
}

static uint32_t tick_ms() { return millis(); }

static bool read_touch(uint8_t *bytes)
{
    Wire.beginTransmission(0x15);
    Wire.write(0x02);
    if (Wire.endTransmission(false) || Wire.requestFrom(0x15, 5) != 5) return false;
    for (int i = 0; i < 5; ++i) bytes[i] = Wire.read();
    return true;
}

static void send_pixels(lv_display_t *, const lv_area_t *a, uint8_t *px)
{
    // LVGL renders little-endian RGB565. Send the high byte first over QSPI.
    lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(s_panel, a->x1, a->y1,
                                              a->x2 + 1, a->y2 + 1, px));
}

static void wait_pixels(lv_display_t *)
{
    if (xSemaphoreTake(s_xferSem, pdMS_TO_TICKS(250)) != pdTRUE) haltTest("LCD DMA timeout");
}

#include "demo_ui.h"

static void check_psram()
{
    Serial.printf("ESP32-C5 revision %u, PSRAM total=%u free=%u bytes\n",
                  ESP.getChipRevision(), ESP.getPsramSize(), ESP.getFreePsram());
    if (!psramFound()) {
        Serial.println("PSRAM unavailable or disabled; using internal display buffers");
        return;
    }
    constexpr size_t count = 32768;
    volatile uint32_t *p = (uint32_t *)ps_malloc(count * sizeof(uint32_t));
    if (!p) {
        Serial.println("PSRAM 128 KiB allocation FAILED");
        return;
    }
    bool ok = true;
    for (uint32_t mask : {0xA55AA55Au, 0x5AA55AA5u}) {
        for (size_t i = 0; i < count; ++i) p[i] = mask ^ i;
        for (size_t i = 0; i < count; ++i) {
            if (p[i] != (mask ^ i)) { ok = false; break; }
        }
    }
    free((void *)p);
    Serial.printf("PSRAM 128 KiB read/write %s\n", ok ? "PASS" : "FAILED");
}

void setup()
{
    Serial.begin(115200);
    delay(900);
    check_psram();
    if (!Wire.begin(IIC_SDA, IIC_SCL, 400000) || !ioExp.begin(Wire))
        haltTest("TCA9554 init failed");
    lcdHardwareReset();
    if (!displayInit()) haltTest("CO5300 init failed");
    uint8_t report[5];
    if (!read_touch(report)) Serial.println("Touch 0x15 unavailable, polling will continue");
    start_ui();
    Serial.println("LVGL 368x448 RGB565, internal DMA buffers");
}

void loop()
{
    lv_timer_handler();
    delay(5);
}
