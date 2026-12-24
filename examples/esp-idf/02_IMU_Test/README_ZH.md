# 02_IMU_Test

[English](README.md) | [简体中文](README_ZH.md)

每 200 ms 输出三轴加速度（g）和角速度（dps）。量程为 ±4 g 和 ±512 dps。平放静止时加速度合量应接近 1 g。

[main.c](main/main.c) · [IMU_Test.c](main/IMU_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
