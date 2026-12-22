# 板载外设测试

[English](README.md) | [简体中文](README_ZH.md)

## 功能

在一个 ESP-IDF 工程中提供显示、IMU、RTC、microSD、电池和音频测试。默认运行音频回环。

## 硬件需求

ESP32-C5-Touch-AMOLED-1.8 开发板和 USB 数据线。 SD 测试需要 microSD 卡，电池测试可连接兼容的 3.7 V 电池。

## 怎么运行

在工程目录运行以下命令。切换测试时，修改 `main/main.c` 中的 `EXAMPLE_*` 宏，确保恰好一个为 `1`。

请使用仓库首页所列的 ESP-IDF 版本。每套 ESP-IDF 环境只需执行一次 `python -m pip install esp-bmgr-assist`。

```powershell
$env:IDF_TARGET = 'esp32c5'
idf.py bmgr -b esp32_c5_touch_amoled_1_8
idf.py build flash monitor
```

Board Manager 提供 I2C 总线及 IMU、RTC 地址。显示、存储和音频仍由 BSP 初始化。

## 预期现象

默认测试将麦克风输入送至扬声器，并通过串口报告音频电平。显示测试在 AMOLED 上显示彩条，其余测试通过串口输出结果。

## 常见问题

LCD 和 microSD 共用 SPI 总线，请分别运行对应测试。出现音频啸叫时调低音量。
