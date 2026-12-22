# IMU_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

读取 QMI8658 的加速度和角速度。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。

## 怎么运行

在 Arduino IDE 安装首页所列的 Espressif ESP32 板卡包，并将草图簿设为 `examples/arduino/`。开发板选 `ESP32C5 Dev Module`，启用 PSRAM 和 USB CDC On Boot，Flash Size 选 `16MB`，分区选 `16M Flash (3MB APP/9.9MB FATFS)`。打开同名 `.ino` 并上传。

## 预期现象

移动开发板，串口监视器中的读数随之变化。

## 常见问题

使用仓库随附的 SensorLib。
