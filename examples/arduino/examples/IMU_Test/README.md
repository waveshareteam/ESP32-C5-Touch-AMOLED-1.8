# IMU_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

Read acceleration and angular velocity from the QMI8658 IMU.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable.

## How to Run

Install the Espressif ESP32 board package listed on the repository homepage and set the sketchbook to `examples/arduino/`. Select `ESP32C5 Dev Module`, enable PSRAM and USB CDC On Boot, select `16MB` Flash Size and `16M Flash (3MB APP/9.9MB FATFS)` as the partition scheme, then open and upload the matching `.ino`.

## Expected Result

Move the board to see the readings change in the serial monitor.

## Troubleshooting

Use the bundled SensorLib.
