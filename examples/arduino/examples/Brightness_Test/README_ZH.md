# Brightness_Test

[English](README.md) | [简体中文](README_ZH.md)

## 功能

此草图显示白屏，并将面板亮度从 10% 扫描到 100%。

## 硬件需求

- ESP32-C5-Touch-AMOLED-1.8 开发板
- 使用板载 CO5300 AMOLED。显示帧缓冲需要启用 PSRAM。

## 怎么运行

安装 Arduino-ESP32 `3.3.10`，选择 `ESP32C5 Dev Module`，启用 16 MB Flash 和 PSRAM，然后上传 `Brightness_Test.ino`。

## 预期现象

屏幕保持白色，亮度档位输出到串口。

## 常见问题

运行期间屏幕亮度会持续变化。
