# 03_RTC_Test

[English](README.md) | [简体中文](README_ZH.md)

Reads every second. Initializes an invalid clock from build time. To force a reset, flash once with SET_TIME_ONCE set to 1 in RTC_Test.c, then restore 0 and flash again.

[main.c](main/main.c) · [RTC_Test.c](main/RTC_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
