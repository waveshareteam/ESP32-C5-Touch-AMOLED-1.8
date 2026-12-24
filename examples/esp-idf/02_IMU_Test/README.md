# 02_IMU_Test

[English](README.md) | [简体中文](README_ZH.md)

Logs acceleration in g and angular velocity in dps every 200 ms. Ranges are ±4 g and ±512 dps.

[main.c](main/main.c) · [IMU_Test.c](main/IMU_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
