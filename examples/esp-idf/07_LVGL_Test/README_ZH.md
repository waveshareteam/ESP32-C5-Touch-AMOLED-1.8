# 07_LVGL_Test

[English](README.md) | [简体中文](README_ZH.md)

LVGL 9.5 官方 Widgets Demo 使用 368 × 448 小屏布局。点击 Profile、Analytics、Shop 切换页面，拖动列表并测试触摸。

[main.c](main/main.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
