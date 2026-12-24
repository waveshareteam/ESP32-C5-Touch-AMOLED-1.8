# 06_Audio_Test

[English](README.md) | [简体中文](README_ZH.md)

24 kHz、PCM16、麦克风增益 18 dB、音量 100。REC 2s 时关闭功放并录音，PLAY 2s 时回放，同时输出峰值、平均绝对值和削波数。循环执行。

[main.c](main/main.c) · [Audio_Test.c](main/Audio_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
