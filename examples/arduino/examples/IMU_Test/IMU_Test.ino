/*
 * IMU_Test.ino
 * ESP32-C5-Touch-AMOLED-1.8 6-axis sensor test (Arduino port)
 *
 * Corresponds to ESP-IDF example: main/examples/02_IMU_Test/IMU_Test.c
 * Sensor: QMI8658 (I2C address 0x6B, SDA=GPIO8 SCL=GPIO9, 400kHz)
 *         Interrupt pin QMI_INT sits on TCA9554 P6 (this example polls,
 *         so the interrupt is not needed)
 *
 * Library: SensorLib by lewisxhe (search "SensorLib" in Library Manager)
 * Board package: esp32 by Espressif >= v3.2.0
 */

#include <Arduino.h>
#include <Wire.h>
#include <SensorQMI8658.hpp>

#define IIC_SDA       8
#define IIC_SCL       9
#define IIC_FREQ_HZ   400000

SensorQMI8658 qmi;

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("IMU_Test: QMI8658");

    if (!Wire.begin(IIC_SDA, IIC_SCL, IIC_FREQ_HZ)) {
        Serial.println("I2C init failed");
        while (true) delay(1000);
    }

    // SensorLib 0.4.x begin() takes no frequency parameter;
    // the 400kHz rate was set by Wire.begin() above
    if (!qmi.begin(Wire, QMI8658_L_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
        Serial.println("QMI8658 not found at 0x6B, halt");
        while (1) delay(1000);
    }
    Serial.println("QMI8658 found");

    // The library's init() calls Wire.begin() again without arguments,
    // resetting the bus to 100kHz; restore it here
    Wire.setClock(IIC_FREQ_HZ);

    // Accelerometer: +/-4g, 500Hz; Gyroscope: +/-512dps, 448.4Hz
    // (the QMI8658 gyro has no exact 500Hz setting)
    if (!qmi.configAccelerometer(SensorQMI8658::ACC_RANGE_4G,
                                 SensorQMI8658::ACC_ODR_500Hz,
                                 SensorQMI8658::LPF_MODE_0)) {
        Serial.println("config accelerometer failed");
        while (true) delay(1000);
    }
    if (!qmi.configGyroscope(SensorQMI8658::GYR_RANGE_512DPS,
                             SensorQMI8658::GYR_ODR_448_4Hz,
                             SensorQMI8658::LPF_MODE_0)) {
        Serial.println("config gyroscope failed");
        while (true) delay(1000);
    }

    if (!qmi.enableAccelerometer() || !qmi.enableGyroscope()) {
        Serial.println("QMI8658 enable failed");
        while (true) delay(1000);
    }
    Serial.println("Accel + Gyro enabled");
}

void loop()
{
    if (qmi.getDataReady()) {
        float ax = 0, ay = 0, az = 0;
        float gx = 0, gy = 0, gz = 0;
        bool hasAcc = qmi.getAccelerometer(ax, ay, az);
        bool hasGyr = qmi.getGyroscope(gx, gy, gz);
        if (hasAcc) {
            Serial.printf("ACC  X:%9.3f Y:%9.3f Z:%9.3f g\n", ax, ay, az);
        }
        if (hasGyr) {
            Serial.printf("GYRO X:%9.2f Y:%9.2f Z:%9.2f dps\n", gx, gy, gz);
        }
        Serial.println("------------------------------");
    }
    delay(200);
}
