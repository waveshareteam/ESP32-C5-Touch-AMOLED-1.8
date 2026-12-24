# RTC_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

Read the date and time from the PCF85063 RTC.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable.

## How to Run

Install the Espressif ESP32 board package listed on the repository homepage and set the sketchbook to `examples/arduino/`. Select `ESP32C5 Dev Module`, disable PSRAM and enable USB CDC On Boot, select `16MB` Flash Size and `16M Flash (3MB APP/9.9MB FATFS)` as the partition scheme, then open and upload the matching `.ino`.

## Expected Result

The serial monitor prints the current date and time.

## Troubleshooting

A valid clock is preserved. An invalid clock is initialized from build time, which excludes upload time. To force a reset, upload with `SET_TIME_ONCE` set to `1`, then restore `0` and upload again.
