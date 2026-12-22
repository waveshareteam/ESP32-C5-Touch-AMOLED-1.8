# Display_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

在 CO5300 AMOLED 上循环显示彩条和纯色。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。

## 怎么运行

在 Arduino IDE 安装首页所列的 Espressif ESP32 板卡包，并将草图簿设为 `examples/arduino/`。开发板选 `ESP32C5 Dev Module`，启用 PSRAM 和 USB CDC On Boot，Flash Size 选 `16MB`，分区选 `16M Flash (3MB APP/9.9MB FATFS)`。打开同名 `.ino` 并上传。

## 预期现象

屏幕循环显示彩条和纯色。

## 常见问题

帧缓冲需要启用 PSRAM。请保留草图附带的 `build_opt.h` 和面板驱动。
