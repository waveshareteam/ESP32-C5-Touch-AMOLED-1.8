/*
 * Display_Test.ino
 * ESP32-C5-Touch-AMOLED-1.8 display + TE tearing-prevention test (Arduino port)
 *
 * Corresponds to ESP-IDF example: main/examples/01_Display_Test/Display_Test.c
 *
 * This sketch does NOT use Arduino_GFX. It drives the panel through the
 * official ESP esp_lcd refresh path built into arduino-esp32 v3.x, i.e. the
 * exact same data pipeline as the board BSP:
 *
 *   spi_bus_initialize (QSPI)
 *     -> esp_lcd_new_panel_io_spi (pclk 40MHz, trans_queue_depth=10)
 *     -> esp_lcd_new_panel_co5300 (official component source v2.1.0 in this folder)
 *     -> esp_lcd_panel_draw_bitmap() DMA transactions queued back-to-back
 *     -> on_color_trans_done counting semaphore waits for full-frame completion
 *     -> TE(GPIO1) rising-edge vsync binary semaphore starts each frame in v-blank
 *
 * Why Arduino_GFX must not be used: it takes the spi_device_polling
 * single-transaction path, queue_size=1, one transaction per 2KB (1024
 * pixels), with the CPU blocking on every chunk. One frame becomes 161
 * transactions with software gaps in between; at 40MHz the effective
 * throughput drops below 60fps and the write is overtaken by the panel
 * scanout, causing tearing. The official path needs only 2 DMA
 * transactions per frame (336 lines + 112 lines), queued ahead of time
 * with zero bus gaps, so 40MHz finishes well within the 16.7ms frame.
 *
 * Hardware:
 *   CO5300 AMOLED 368x448, QSPI 4-line
 *     CS=GPIO10 SCK=GPIO6 D0=GPIO7 D1=GPIO2 D2=GPIO5 D3=GPIO4 TE=GPIO1
 *     RESET sits on TCA9554 IO expander P1 (not a direct MCU GPIO)
 *     GRAM column offset X_GAP = 16
 *
 * Board package: esp32 by Espressif v3.3.x (ships the ESP-IDF 5.5 esp_lcd)
 * No third-party graphics library needed; esp_lcd_co5300*.c/.h in this
 * folder are the official panel driver sources.
 */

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
static SemaphoreHandle_t         s_vsyncSem = NULL;   // given on every TE pulse
static SemaphoreHandle_t         s_xferSem  = NULL;   // given on every DMA color transaction
static volatile bool             s_teEnabled = false;

static uint16_t *s_frontBuf = NULL;
static uint16_t *s_backBuf  = NULL;
static uint16_t *s_drawBuf  = NULL;

/* TE rising edge: marks arrival of the vertical blanking period */
static void IRAM_ATTR tearIsrHandler(void *)
{
    if (s_teEnabled && s_vsyncSem != NULL) {
        BaseType_t highWake = pdFALSE;
        xSemaphoreGiveFromISR(s_vsyncSem, &highWake);
        if (highWake == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
}

/* One DMA color transaction finished (esp_lcd panel IO callback, ISR context) */
static bool IRAM_ATTR panelXferDoneCb(esp_lcd_panel_io_handle_t,
                                      esp_lcd_panel_io_event_data_t *, void *)
{
    if (s_xferSem != NULL) {
        BaseType_t highWake = pdFALSE;
        xSemaphoreGiveFromISR(s_xferSem, &highWake);
        if (highWake == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
    return false;
}

static bool waitVsync(uint32_t timeoutMs)
{
    return xSemaphoreTake(s_vsyncSem, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

static bool waitXferDone(uint32_t timeoutMs)
{
    return xSemaphoreTake(s_xferSem, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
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

/* ── Display init: full replica of the bsp_display_init() official path ── */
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

    /* 2. Given once per finished DMA color transaction (at most 2 chunks
       per frame; counting headroom of 16) */
    s_xferSem = xSemaphoreCreateCounting(16, 0);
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

    /* 5. Full-frame double buffers in PSRAM (DMA-capable), same as BSP */
    const size_t frameBytes = LCD_WIDTH * LCD_HEIGHT * (LCD_BPP / 8);
    s_frontBuf = (uint16_t *)heap_caps_malloc(
        frameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    s_backBuf = (uint16_t *)heap_caps_malloc(
        frameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!s_frontBuf || !s_backBuf) {
        Serial.println("frame buffer alloc failed (enable OPI PSRAM 8MB)");
        return false;
    }
    s_drawBuf = s_frontBuf;

    /* 6. TE GPIO: input with pull-down, interrupt on rising edge */
    s_vsyncSem = xSemaphoreCreateBinary();
    if (!s_vsyncSem) return false;
    gpio_config_t teCfg = {};
    teCfg.pin_bit_mask = 1ULL << LCD_TE_PIN;
    teCfg.mode = GPIO_MODE_INPUT;
    teCfg.pull_up_en = GPIO_PULLUP_DISABLE;
    teCfg.pull_down_en = GPIO_PULLDOWN_ENABLE;
    teCfg.intr_type = GPIO_INTR_POSEDGE;
    if (gpio_config(&teCfg) != ESP_OK) {
        Serial.println("TE gpio_config failed");
        return false;
    }
    ret = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        Serial.printf("gpio_install_isr_service failed 0x%x\n", ret);
        return false;
    }
    if (gpio_isr_handler_add((gpio_num_t)LCD_TE_PIN, tearIsrHandler, NULL) != ESP_OK) return false;
    s_teEnabled = true;

    /* 7. Drain trans-done events from the init commands, then check TE liveness */
    while (xSemaphoreTake(s_xferSem, 0) == pdTRUE) {}
    if (waitVsync(100)) {
        Serial.println("TE signal detected, vsync ready");
    } else {
        Serial.println("TE signal NOT detected, tearing prevention inactive");
        s_teEnabled = false;
    }
    return true;
}

/* Get the other draw buffer (double-buffer rotation, same as BSP acquire_draw_buffer) */
static uint16_t *acquireDrawBuffer()
{
    s_drawBuf = (s_drawBuf == s_frontBuf) ? s_backBuf : s_frontBuf;
    return s_drawBuf;
}

/*
 * Full-frame flush, aligned with BSP display_flush_frame_buffer():
 *  - first wait for the TE vertical blanking period;
 *  - split the frame into two DMA transactions of 336 lines, queued back
 *    to back (queue depth 10);
 *  - then wait for both trans-done events so the buffer is only reused
 *    after the transfer completes.
 */
static void flushFrameBuffer(uint16_t *buffer)
{
    const uint16_t transferLines = LCD_MAX_TRANSFER / (LCD_WIDTH * (LCD_BPP / 8));
    uint16_t y = 0;
    uint32_t chunkCount = 0;

    waitVsync(100);

    while (y < LCD_HEIGHT) {
        uint16_t lines = (LCD_HEIGHT - y > transferLines) ?
                         transferLines : (LCD_HEIGHT - y);
        if (esp_lcd_panel_draw_bitmap(
            s_panel, 0, y, LCD_WIDTH, y + lines,
            buffer + ((size_t)y * LCD_WIDTH)) != ESP_OK) haltTest("LCD draw failed");
        y += lines;
        chunkCount++;
    }

    while (chunkCount-- > 0) {
        if (!waitXferDone(100)) haltTest("LCD DMA timeout");
    }
}

/* ── Frame content (identical to the IDF Display_Test.c) ────────── */
#define COLOR_BAR_COUNT 8
static const uint16_t colorbarPalette[COLOR_BAR_COUNT] = {
    0xF800, 0xFFE0, 0x07E0, 0x07FF,   // red yellow green cyan
    0x001F, 0xF81F, 0xFFFF, 0x0000,   // blue magenta white black
};

static const uint16_t solidColors[] = {
    0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000   // red green blue white black
};
static const char *solidNames[] = {
    "red", "green", "blue", "white", "black"
};

static void fillColorbarBuffer(uint16_t *buffer)
{
    const uint16_t barWidth = LCD_WIDTH / COLOR_BAR_COUNT;
    for (uint16_t y = 0; y < LCD_HEIGHT; ++y) {
        for (uint16_t x = 0; x < LCD_WIDTH; ++x) {
            uint16_t idx = x / barWidth;
            if (idx >= COLOR_BAR_COUNT) idx = COLOR_BAR_COUNT - 1;
            buffer[(size_t)y * LCD_WIDTH + x] = colorbarPalette[idx];
        }
    }
}

static void fillSolidBuffer(uint16_t *buffer, uint16_t color)
{
    uint32_t pair = ((uint32_t)color << 16) | color;
    uint32_t *p = (uint32_t *)buffer;
    for (size_t i = 0; i < ((size_t)LCD_WIDTH * LCD_HEIGHT) / 2; ++i) {
        p[i] = pair;
    }
}

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("Display_Test: CO5300 esp_lcd QSPI + TE");

    // I2C expander: hard-reset the panel first
    if (!Wire.begin(IIC_SDA, IIC_SCL, 400000) || !ioExp.begin(Wire))
        haltTest("TCA9554 init failed");
    lcdHardwareReset();

    if (!displayInit()) {
        Serial.println("display init FAILED, halt");
        while (1) delay(1000);
    }

    // Same as IDF: draw one 8-color bar frame first, hold for 1 second
    Serial.println("Draw RGB colorbar");
    uint16_t *buf = acquireDrawBuffer();
    fillColorbarBuffer(buf);
    flushFrameBuffer(buf);
    delay(1000);
}

void loop()
{
    static uint8_t colorIndex = 0;

    Serial.printf("Fill solid color: %s\n", solidNames[colorIndex]);
    uint16_t *buf = acquireDrawBuffer();
    fillSolidBuffer(buf, solidColors[colorIndex]);
    flushFrameBuffer(buf);

    delay(5);
    colorIndex++;
    if (colorIndex >= sizeof(solidColors) / sizeof(solidColors[0])) {
        colorIndex = 0;
    }
    delay(100);
}
