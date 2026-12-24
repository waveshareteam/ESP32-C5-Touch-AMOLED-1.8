/*
 * Bat_Test.ino
 * ESP32-C5-Touch-AMOLED-1.8 PMU / battery test (Arduino port)
 *
 * Corresponds to ESP-IDF example: main/examples/05_Bat_Test/Bat_Test.c
 * Chip: AXP2101 (I2C address 0x34, SDA=GPIO8 SCL=GPIO9, 400kHz)
 *
 * Library: XPowersLib by lewisxhe (search "XPowersLib" in Library Manager)
 * Board package: esp32 by Espressif >= v3.2.0
 *
 * Note: the AXP2101 has no charge/discharge current ADC, so the library
 *       provides no current readings (same as the IDF version).
 *       Battery percentage comes from the internal fuel gauge; the first
 *       use requires one full charge/discharge cycle to complete
 *       learning calibration.
 */

#define XPOWERS_CHIP_AXP2101    // must be defined before including XPowersLib.h
#include <Arduino.h>
#include <Wire.h>
#include "XPowersLib.h"

#define IIC_SDA       8
#define IIC_SCL       9
#define IIC_FREQ_HZ   400000

XPowersPMU power;

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("Bat_Test: AXP2101");

    if (!Wire.begin(IIC_SDA, IIC_SCL, IIC_FREQ_HZ)) {
        Serial.println("I2C init failed");
        while (true) delay(1000);
    }

    // XPowersLib 0.3.x begin() takes no I2C frequency argument (4-param version)
    if (!power.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
        Serial.println("AXP2101 not found at 0x34, halt");
        while (1) delay(1000);
    }
    // begin() resets Wire to the default 100kHz; restore 400kHz here
    Wire.setClock(IIC_FREQ_HZ);
    Serial.printf("AXP2101 found, chip id = 0x%02X\n", power.getChipID());

    // Disable TS (NTC) pin detection to avoid affecting charging;
    // enable the ADC channels we need
    power.disableTSPinMeasure();
    power.enableBattDetection();
    power.enableVbusVoltageMeasure();
    power.enableBattVoltageMeasure();
    power.enableSystemVoltageMeasure();
    power.enableTemperatureMeasure();
}

void loop()
{
    const char *state;
    if (power.isCharging()) {
        state = "Charging";
    } else if (power.isDischarge()) {
        state = "Discharging";
    } else {
        state = "Idle";
    }

    Serial.printf("State: %s\n", state);
    Serial.printf("VBUS:  %s, %s, %u mV\n",
                  power.isVbusIn() ? "present" : "absent",
                  power.isVbusGood() ? "good" : "bad",
                  power.isVbusIn() ? power.getVbusVoltage() : 0);
    if (power.isBatteryConnect()) {
        Serial.printf("VBAT:  %u mV, %d %%\n",
                      power.getBattVoltage(), power.getBatteryPercent());
    } else {
        Serial.println("Battery: absent");
    }
    Serial.printf("VSYS:  %u mV\n", power.getSystemVoltage());
    Serial.printf("Temp:  %.1f C\n", power.getTemperature());
    Serial.println("------------------------------");

    delay(2000);
}
