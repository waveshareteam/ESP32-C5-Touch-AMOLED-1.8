# 01_Display_Test

[English](README.md) | [简体中文](README_ZH.md)

上电显示 8 色竖条 1 秒，随后循环显示红、绿、蓝、白、黑。RGB565 发送前交换高低字节。

[main.c](main/main.c) · [Display_Test.c](main/Display_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
