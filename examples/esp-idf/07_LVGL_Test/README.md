# 07_LVGL_Test

[English](README.md) | [简体中文](README_ZH.md)

The LVGL 9.5 Widgets Demo uses the 368 × 448 compact layout. Tap Profile, Analytics and Shop and scroll to test touch.

[main.c](main/main.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
