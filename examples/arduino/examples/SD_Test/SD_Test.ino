/*
 * SD_Test.ino
 * ESP32-C5-Touch-AMOLED-1.8 SD card read/write test (Arduino port)
 *
 * Corresponds to ESP-IDF example: main/examples/04_SD_Test/SD_Test.c
 *
 * Hardware wiring (SDSPI mode, shares the SPI2 bus with the LCD QSPI):
 *   CLK=GPIO6  MOSI(D0)=GPIO7  MISO(D1)=GPIO2
 *   CS is not on a MCU pin but on the TCA9554 IO expander P2 (I2C 0x20)
 *
 * Why the plain Arduino SD library cannot be used:
 *   SD.begin(cs) needs a native GPIO number for chip select, while this
 *   board's CS lives on an I2C expander. This sketch uses the ESP-IDF
 *   SDSPI stack instead, with CS configured as GPIO_NUM_NC (the driver
 *   does not manage CS) and CS driven manually through the TCA9554:
 *     1) after power-up keep CS=high and clock out 80 cycles manually to
 *        complete the SD native -> SPI mode bootstrapping
 *     2) drive CS=low and hold it, then let the SDSPI driver enumerate
 *        and mount the card
 *
 * Board package: esp32 by Espressif >= v3.2.0
 * Note: do not initialize the LCD while testing SD (shared CLK/D0/D1).
 */

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <stdio.h>
#include <string.h>

#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"
#include "esp_vfs_fat.h"

/* ── Pins ──────────────────────────────────────────────────────── */
#define IIC_SDA          8
#define IIC_SCL          9
#define SD_CLK           6
#define SD_MOSI          7
#define SD_MISO          2

#define TCA9554_ADDR     0x20
#define EXP_PIN_SD_CS    2

/* ── TCA9554 ───────────────────────────────────────────────────── */
class Tca9554 {
public:
    bool begin(TwoWire &w) {
        _w = &w;
        return writeReg(0x03, 0xF1) == 0;      // P1/P2/P3 as outputs
    }
    void writePin(uint8_t pin, uint8_t level) {
        uint8_t out = readReg(0x01);
        if (level) out |=  (1 << pin);
        else       out &= ~(1 << pin);
        writeReg(0x01, out);
    }
private:
    TwoWire *_w;
    uint8_t readReg(uint8_t reg) {
        _w->beginTransmission(TCA9554_ADDR);
        _w->write(reg);
        _w->endTransmission();
        _w->requestFrom(TCA9554_ADDR, (uint8_t)1);
        return _w->available() ? _w->read() : 0xFF;
    }
    uint8_t writeReg(uint8_t reg, uint8_t val) {
        _w->beginTransmission(TCA9554_ADDR);
        _w->write(reg);
        _w->write(val);
        return _w->endTransmission();
    }
};

static Tca9554 ioExp;
static sdmmc_card_t *s_card = nullptr;

/* Send >=74 clocks while CS is high to boot the SD card into SPI mode */
static void sdSpiModePrelude()
{
    SPISettings settings(400000, MSBFIRST, SPI_MODE0);
    SPI.beginTransaction(settings);
    ioExp.writePin(EXP_PIN_SD_CS, 1);           // CS high
    for (int i = 0; i < 10; ++i) {
        SPI.transfer(0xFF);                      // 80 clocks
    }
    SPI.endTransaction();
    ioExp.writePin(EXP_PIN_SD_CS, 0);           // CS low, keep asserted
}

static void sdWriteReadTest()
{
    const char *path = "/sdcard/arduino_sd_test.txt";
    const char *payload = "ESP32-C5-Touch-AMOLED-1.8 SD card test OK!\r\n";

    FILE *f = fopen(path, "w");
    if (!f) {
        Serial.println("FAILED to open file for write");
        return;
    }
    fputs(payload, f);
    fclose(f);
    Serial.printf("Wrote %u bytes to %s\n", (unsigned)strlen(payload), path);

    char line[128] = {0};
    f = fopen(path, "r");
    if (!f) {
        Serial.println("FAILED to open file for read");
        return;
    }
    if (fgets(line, sizeof(line), f)) {
        Serial.printf("Read back: %s", line);
    }
    fclose(f);
}

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("SD_Test: SDSPI + TCA9554 CS");

    // 1. I2C expander: SD_CS as output, default high
    Wire.begin(IIC_SDA, IIC_SCL, 400000);
    ioExp.begin(Wire);
    ioExp.writePin(EXP_PIN_SD_CS, 1);

    // 2. Arduino SPI initializes SPI2_HOST (the same bus the IDF sdspi uses)
    SPI.begin(SD_CLK, SD_MISO, SD_MOSI, -1);

    // 3. Boot the SD card into SPI mode
    sdSpiModePrelude();

    // 4. The bus was already initialized by Arduino SPI; a repeated
    //    spi_bus_initialize returning INVALID_STATE is expected and fine
    spi_bus_config_t buscfg = {
        .mosi_io_num = SD_MOSI,
        .miso_io_num = SD_MISO,
        .sclk_io_num = SD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 16 * 1024,
    };
    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        Serial.printf("spi_bus_initialize failed: 0x%x\n", ret);
        return;
    }

    /* 5. SDSPI device (CS is NOT handed to the driver; the TCA9554 keeps
       driving it manually).
       gpio_cs = GPIO_NUM_NC is SDSPI_SLOT_NO_CS: the driver skips every
       CS GPIO operation and the card-select line is fully preset by the
       expander above (CS held low).
       Note: esp_vfs_fat_sdspi_mount() must be used -- ESP32-C5 has no
       SDMMC parallel host peripheral, so esp_vfs_fat_sdmmc_mount exists
       only as a header declaration and is absent from the C5 prebuilt
       libraries (link error) */
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;   // 20MHz; drop to SDMMC_FREQ_PROBING (400k) if unstable

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = SDSPI_SLOT_NO_CS;

    esp_vfs_fat_mount_config_t mountCfg = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };

    ret = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &mountCfg, &s_card);
    if (ret != ESP_OK) {
        Serial.printf("SD mount failed: 0x%x (%s)\n", ret, esp_err_to_name(ret));
        ioExp.writePin(EXP_PIN_SD_CS, 1);
        return;
    }

    Serial.println("SD card mounted at /sdcard");
    Serial.printf("Card size: %llu MB\n",
                  ((uint64_t)s_card->csd.capacity * s_card->csd.sector_size) / (1024 * 1024));

    // 6. Read/write test
    sdWriteReadTest();
    Serial.println("SD test finished.");
}

void loop()
{
    // The test runs once; keep CS asserted and print a heartbeat
    static uint32_t last = 0;
    if (millis() - last > 5000) {
        last = millis();
        Serial.println("SD card OK");
    }
    delay(100);
}
