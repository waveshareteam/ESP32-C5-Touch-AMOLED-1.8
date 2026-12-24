/*
 * RTC_Test.ino
 * ESP32-C5-Touch-AMOLED-1.8 real-time clock test (Arduino port)
 *
 * Corresponds to ESP-IDF example: main/examples/03_RTC_Test/RTC_Test.c
 * Chip: PCF85063 (fixed I2C address 0x51, SDA=GPIO8 SCL=GPIO9, 400kHz)
 *       Backed by a coin cell; once set, time survives power-off
 *
 * Library: SensorLib by lewisxhe (search "SensorLib" in Library Manager)
 * Board package: esp32 by Espressif >= v3.2.0
 *
 * Automatically seed an invalid clock from build time.
 */

#include <Arduino.h>
#include <Wire.h>
#include <SensorPCF85063.hpp>

#define IIC_SDA       8
#define IIC_SCL       9
#define IIC_FREQ_HZ   400000

#define SET_TIME_ONCE   0     // 1 forces build time on every boot

SensorPCF85063 rtc;

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("RTC_Test: PCF85063");

    if (!Wire.begin(IIC_SDA, IIC_SCL, IIC_FREQ_HZ)) {
        Serial.println("I2C init failed");
        while (true) delay(1000);
    }

    // Local SensorLib signature: begin(Wire, sda, scl); the PCF85063
    // address is fixed at 0x51
    if (!rtc.begin(Wire, IIC_SDA, IIC_SCL)) {
        Serial.println("PCF85063 not found at 0x51, halt");
        while (1) delay(1000);
    }
    Serial.println("PCF85063 found");

    // The library's init() calls Wire.begin() again without arguments,
    // resetting the bus to 100kHz; restore it here
    Wire.setClock(IIC_FREQ_HZ);

    if (SET_TIME_ONCE || !rtc.isClockIntegrityGuaranteed()) {
        rtc.setDateTime(RTC_DateTime(__DATE__, __TIME__));
        Serial.println("RTC initialized from build time");
    }

}

void loop()
{
    if (!rtc.isRunning() || !rtc.isClockIntegrityGuaranteed()) {
        Serial.println("RTC invalid or stopped");
        delay(1000);
        return;
    }
    RTC_DateTime t = rtc.getDateTime();
    // Local SensorLib keeps RTC_DateTime fields private; use the getters
    Serial.printf("PCF85063 time: %04u-%02u-%02u weekday=%u %02u:%02u:%02u\n",
                  t.getYear(), t.getMonth(), t.getDay(), t.getWeek(),
                  t.getHour(), t.getMinute(), t.getSecond());
    delay(1000);
}
