# 出厂固件

[English](README.md) | [简体中文](README_ZH.md)

## 功能

固件开机直接进入桌面，可通过桌面应用单独测试板载外设。

## 硬件需求

- ESP32-C5-Touch-AMOLED-1.8 开发板
- 可读取的 FAT32 microSD 卡，用于媒体应用
- 用于 Battery 应用的电池

## 怎么运行

在此目录使用 ESP-IDF `v5.5.5` 编译、烧录并查看串口日志。

```powershell
idf.py build
idf.py -p COMx flash monitor
```

## 预期现象

首次开机和以后重启均直接进入桌面。

## 常见问题

请在完整仓库内构建，工程会从 `../esp-idf/components/` 加载共用 BSP。天气服务需要单独配置 API 信息。
