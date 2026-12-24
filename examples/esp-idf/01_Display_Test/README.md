# 01_Display_Test

[English](README.md) | [简体中文](README_ZH.md)

Displays eight bars for one second, then cycles through red, green, blue, white and black.

[main.c](main/main.c) · [Display_Test.c](main/Display_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
