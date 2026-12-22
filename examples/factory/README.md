# Factory Firmware

[English](README.md) | [简体中文](README_ZH.md)

## What It Does

The firmware opens the desktop and provides individual peripheral test apps.

## Hardware Required

- ESP32-C5-Touch-AMOLED-1.8 board
- A readable FAT32 microSD card for media apps
- A battery for the Battery app

## How to Run

Use ESP-IDF `v5.5.5` from this directory, then flash and monitor the board.

```powershell
idf.py build
idf.py -p COMx flash monitor
```

## Expected Result

The board opens the desktop on first boot and on subsequent boots.

## Troubleshooting

Build from the complete repository so the project can find the shared BSP in `../esp-idf/components/`. The weather service needs its own API configuration.
