# RTC_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

读取 PCF85063 实时时钟的日期和时间。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。

## 怎么运行

在 Arduino IDE 安装首页所列的 Espressif ESP32 板卡包，并将草图簿设为 `examples/arduino/`。开发板选 `ESP32C5 Dev Module`，将 PSRAM 设为 Disabled，启用 USB CDC On Boot，Flash Size 选 `16MB`，分区选 `16M Flash (3MB APP/9.9MB FATFS)`。打开同名 `.ino` 并上传。

## 预期现象

串口监视器打印当前日期和时间。

## 常见问题

默认保留有效时间。时钟失效时自动写入编译时间。需要强制校时时，将 `SET_TIME_ONCE` 设为 `1` 烧录一次，再改回 `0` 重新烧录。编译时间与实际时间会有烧录延迟。
