# Onboard Peripheral Tests

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

A single ESP-IDF project provides display, IMU, RTC, microSD, battery and audio tests. The default is audio loopback.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable. Insert a microSD card for the storage test and connect a compatible 3.7 V battery for battery readings.

## How to Run

From this project directory run the commands below. To select another test, set exactly one `EXAMPLE_*` macro in `main/main.c` to `1`.

Use an ESP-IDF version listed on the repository homepage. Install `esp-bmgr-assist` once per ESP-IDF environment with `python -m pip install esp-bmgr-assist`.

```powershell
$env:IDF_TARGET = 'esp32c5'
idf.py bmgr -b esp32_c5_touch_amoled_1_8
idf.py build flash monitor
```

Board Manager supplies the I2C bus and the IMU and RTC addresses. The BSP initializes display, storage and audio devices.

## Expected Result

The default test routes microphone audio to the speaker and logs levels over serial. The display test shows color bars, and the other tests report results over serial.

## Troubleshooting

The LCD and microSD share the SPI bus. Run their tests separately. Lower the volume if acoustic feedback occurs.
