# 04_SD_Test

[English](README.md) | [简体中文](README_ZH.md)

Insert a FAT card. Creates SDTEST.TMP exclusively, writes and verifies the bytes, removes the temporary file and unmounts. Look for SD write/read verified.

[main.c](main/main.c) · [SD_Test.c](main/SD_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
