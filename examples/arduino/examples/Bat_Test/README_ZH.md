# Bat_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

读取 AXP2101 电源管理芯片的电池和充电信息。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。

## 怎么运行

在 Arduino IDE 安装首页所列的 Espressif ESP32 板卡包，并将草图簿设为 `examples/arduino/`。开发板选 `ESP32C5 Dev Module`，启用 PSRAM 和 USB CDC On Boot，Flash Size 选 `16MB`，分区选 `16M Flash (3MB APP/9.9MB FATFS)`。打开同名 `.ino` 并上传。

## 预期现象

串口监视器输出电池电压、温度、电量和充电状态。

## 常见问题

使用仓库随附的 XPowersLib。连接兼容的 3.7 V 电池后可查看电池读数。
