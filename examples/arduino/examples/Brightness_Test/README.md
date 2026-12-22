# Brightness_Test

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

The sketch displays white and sweeps panel brightness from 10% to 100%.

## Hardware Required

- ESP32-C5-Touch-AMOLED-1.8 board
- Use the onboard CO5300 AMOLED. PSRAM is enabled for the display frame buffer.

## How to Run

Install Arduino-ESP32 `3.3.10`, select `ESP32C5 Dev Module`, enable 16 MB Flash and PSRAM, then upload `Brightness_Test.ino`.

## Expected Result

The panel remains white while brightness steps are printed to Serial.

## Troubleshooting

This test changes the display brightness repeatedly while it runs.
