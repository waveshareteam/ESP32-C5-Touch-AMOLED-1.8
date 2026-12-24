# Audio_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

通过 ES8311 将麦克风声音回放至扬声器，采样格式为 24 kHz、16 位单声道。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。

## 怎么运行

在 Arduino IDE 安装首页所列的 Espressif ESP32 板卡包，并将草图簿设为 `examples/arduino/`。开发板选 `ESP32C5 Dev Module`，启用 PSRAM 和 USB CDC On Boot，Flash Size 选 `16MB`，分区选 `16M Flash (3MB APP/9.9MB FATFS)`。打开同名 `.ino` 并上传。

## 预期现象

循环录音 2 秒（功放关闭），再播放 2 秒，115200 波特率的串口监视器输出 `peak`、`mean_abs` 和 `clipped`。

## 常见问题

请保留草图的 `src/codec/` 目录。请开启 PSRAM，串口显示 REC 时说话。

