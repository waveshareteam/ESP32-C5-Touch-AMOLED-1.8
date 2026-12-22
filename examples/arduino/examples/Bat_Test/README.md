# Bat_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

Read battery and charging information from the AXP2101 PMU.

## Hardware Required

ESP32-C5-Touch-AMOLED-1.8 board and a USB data cable.

## How to Run

Install the Espressif ESP32 board package listed on the repository homepage and set the sketchbook to `examples/arduino/`. Select `ESP32C5 Dev Module`, enable PSRAM and USB CDC On Boot, select `16MB` Flash Size and `16M Flash (3MB APP/9.9MB FATFS)` as the partition scheme, then open and upload the matching `.ino`.

## Expected Result

The serial monitor reports battery voltage, temperature, charge level and charging state.

## Troubleshooting

Use the bundled XPowersLib. Connect a compatible 3.7 V battery to observe battery readings.
