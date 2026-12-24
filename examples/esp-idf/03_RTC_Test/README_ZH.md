# 03_RTC_Test

[English](README.md) | [简体中文](README_ZH.md)

每秒读一次。时间无效或振荡器停止标志置位时写入编译时间，正常重启保留时间。强制校时时把 RTC_Test.c 的 SET_TIME_ONCE 设为 1，烧录一次后改回 0 并重新烧录。

[main.c](main/main.c) · [RTC_Test.c](main/RTC_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
