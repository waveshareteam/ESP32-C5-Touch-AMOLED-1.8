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
#include "driver/gpio.h"
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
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
static sdmmc_card_t *s_card = nullptr;

/* Send >=74 clocks while CS is high to boot the SD card into SPI mode */
static void sdSpiModePrelude()
{
    // Keep the LCD deselected. Only the IDF driver will own SPI2.
    gpio_set_direction(GPIO_NUM_10, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_10, 1);
    gpio_set_direction(GPIO_NUM_7, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_7, 1);
    gpio_set_direction(GPIO_NUM_6, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_6, 0);
    delay(5);
    for (int i = 0; i < 80; ++i) {
        delayMicroseconds(2);
        gpio_set_level(GPIO_NUM_6, 1);
        delayMicroseconds(2);
        gpio_set_level(GPIO_NUM_6, 0);
    }
    ioExp.pinOutput(EXP_PIN_SD_CS, 0);
}

static bool sdWriteReadTest()
{
    const char *path = "/sdcard/SDTEST.TMP";
    const char payload[] = "ESP32-C5-Touch-AMOLED-1.8 SD card test OK!\r\n";
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        Serial.println("Cannot create SDTEST.TMP (existing file, full or read-only card)");
        return false;
    }
    char data[sizeof(payload)] = {};
    bool ok = write(fd, payload, sizeof(payload)-1) == sizeof(payload)-1;
    if (close(fd) != 0) ok = false;
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t count = fread(data, 1, sizeof(data), f);
        ok = ok && !ferror(f) && count == sizeof(payload)-1 && !memcmp(data, payload, count);
        if (fclose(f) != 0) ok = false;
    } else ok = false;
    if (remove(path) != 0) Serial.println("Cannot remove SDTEST.TMP");
    return ok;
}

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("SD_Test: SDSPI + TCA9554 CS");

    // 1. I2C expander: SD_CS as output, default high
    if (!Wire.begin(IIC_SDA, IIC_SCL, 400000) || !ioExp.begin(Wire))
        haltTest("TCA9554 init failed");
    ioExp.pinOutput(EXP_PIN_SD_CS, 1);

    sdSpiModePrelude();
    spi_bus_config_t buscfg = {
        .mosi_io_num = SD_MOSI,
        .miso_io_num = SD_MISO,
        .sclk_io_num = SD_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 16 * 1024,
    };
    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        Serial.printf("spi_bus_initialize failed: 0x%x\n", ret);
        ioExp.pinOutput(EXP_PIN_SD_CS, 1);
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
    host.max_freq_khz = SDMMC_FREQ_PROBING;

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
        ioExp.pinOutput(EXP_PIN_SD_CS, 1);
        return;
    }

    Serial.println("SD card mounted at /sdcard");
    Serial.printf("Card size: %llu MB\n",
                  ((uint64_t)s_card->csd.capacity * s_card->csd.sector_size) / (1024 * 1024));

    bool passed = sdWriteReadTest();
    esp_err_t unmount = esp_vfs_fat_sdcard_unmount("/sdcard", s_card);
    ioExp.pinOutput(EXP_PIN_SD_CS, 1);
    Serial.println(passed ? "SD write/read verified" : "SD write/read FAILED");
    if (unmount != ESP_OK) Serial.println("SD unmount failed");
}

void loop()
{
    delay(1000);
}
