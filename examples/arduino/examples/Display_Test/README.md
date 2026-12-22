# Display_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

Show color bars and solid colors on the CO5300 AMOLED.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable.

## How to Run

Install the Espressif ESP32 board package listed on the repository homepage and set the sketchbook to `examples/arduino/`. Select `ESP32C5 Dev Module`, enable PSRAM and USB CDC On Boot, select `16MB` Flash Size and `16M Flash (3MB APP/9.9MB FATFS)` as the partition scheme, then open and upload the matching `.ino`.

## Expected Result

The screen cycles through color bars and solid fills.

## Troubleshooting

Enable PSRAM for the frame buffers. Keep `build_opt.h` and the bundled panel driver with the sketch.
