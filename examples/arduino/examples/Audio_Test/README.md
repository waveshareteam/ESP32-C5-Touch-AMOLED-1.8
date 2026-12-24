# Audio_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

Record two seconds with the amplifier off, then play the recording through the ES8311 to the speaker at 24 kHz with 16-bit mono samples.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable.

## How to Run

Install the Espressif ESP32 board package listed on the repository homepage and set the sketchbook to `examples/arduino/`. Select `ESP32C5 Dev Module`, enable PSRAM and USB CDC On Boot, select `16MB` Flash Size and `16M Flash (3MB APP/9.9MB FATFS)` as the partition scheme, then open and upload the matching `.ino`.

## Expected Result

The speaker plays microphone input and the 115200-baud serial monitor reports `peak`, `mean_abs` and `clipped`.

## Troubleshooting

Keep `src/codec/` with the sketch. Enable PSRAM and speak during REC.

