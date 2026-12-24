# 05_Bat_Test

[English](README.md) | [简体中文](README_ZH.md)

Logs VBUS, VSYS, charging state and chip temperature every two seconds, plus voltage and percentage when a battery is present.

[main.c](main/main.c) · [Bat_Test.c](main/Bat_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
