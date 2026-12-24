# 05_Bat_Test

[English](README.md) | [简体中文](README_ZH.md)

每 2 秒显示充放电状态、VBUS、VSYS 和芯片温度。连接电池后还显示电池电压和电量。

[main.c](main/main.c) · [Bat_Test.c](main/Bat_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
