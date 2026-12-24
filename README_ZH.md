<div align="center">
  <h1>ESP32-C5-Touch-AMOLED-1.8</h1>
  <p><strong>ESP32-C5 1.8 英寸 368 × 448 QSPI AMOLED 触摸开发板</strong></p>
  <p><a href="README.md">English</a> | <strong>简体中文</strong></p>
  <p>
    <a href="https://github.com/waveshareteam/ESP32-C5-Touch-Amoled-1.8/actions/workflows/build.yml"><img alt="Build" src="https://github.com/waveshareteam/ESP32-C5-Touch-Amoled-1.8/actions/workflows/build.yml/badge.svg"></a>
    <a href="https://github.com/waveshareteam/ESP32-C5-Touch-AMOLED-1.8/releases/tag/v1.0.0"><img alt="Release v1.0.0" src="https://img.shields.io/badge/release-V1.0.0-blue"></a>
    <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MIT-blue"></a>
  </p>
  <p>
    <a href="https://www.waveshare.net/shop/ESP32-C5-Touch-AMOLED-1.8.htm">🛒 产品</a> &middot;
    <a href="firmware/">📦 固件</a> &middot;
    <a href="examples/esp-idf/">🧩 ESP-IDF</a> &middot;
    <a href="examples/arduino/examples/">🔧 Arduino</a> &middot;
    <a href="https://docs.waveshare.net/ESP32-C5/">📖 文档</a>
  </p>
  <p><img src="docs/images/ESP32-C5-Touch-AMOLED-1.8-product.png" alt="ESP32-C5-Touch-AMOLED-1.8" width="500"></p>
</div>

<!-- Public repository metadata -->

---

## ✨ 概述

本仓库提供 ESP-IDF 和 Arduino 外设测试，覆盖显示、惯性测量、实时时钟、microSD、电池和音频。

| 功能 | 器件或接口 |
| --- | --- |
| MCU | ESP32-C5HR8 |
| 存储器 | 16 MB Flash, 8 MB PSRAM (Quad SPI) |
| 显示 | 1.8″ AMOLED, 368 × 448, CO5300 (QSPI) |
| IMU / RTC | QMI8658 / PCF85063 |
| 音频 / 电源管理 | ES8311 / AXP2101 |

## 📦 快速开始

已确认的出厂固件是 ESP32-C5 合并 BIN，烧录起始地址为 `0x0`。

```powershell
python -m pip install esptool
python -m esptool --chip esp32c5 --port COMx erase_flash
python -m esptool --chip esp32c5 --port COMx write_flash 0x0 firmware/ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin
```

将 `COMx` 替换为开发板的串口。擦除 Flash 会清除已有设置和用户数据。

## 🧪 示例

### ESP-IDF

每个例程都是独立工程。打开对应目录即可编译，首次构建需要联网下载组件。

| 示例 | 功能 |
| --- | --- |
| [01_Display_Test](examples/esp-idf/01_Display_Test/README_ZH.md) | CO5300 彩条和纯色显示 |
| [02_IMU_Test](examples/esp-idf/02_IMU_Test/README_ZH.md) | QMI8658 加速度和陀螺仪 |
| [03_RTC_Test](examples/esp-idf/03_RTC_Test/README_ZH.md) | PCF85063A 时间读写 |
| [04_SD_Test](examples/esp-idf/04_SD_Test/README_ZH.md) | TF 卡挂载和文件读写 |
| [05_Bat_Test](examples/esp-idf/05_Bat_Test/README_ZH.md) | AXP2101 电池和电源数据 |
| [06_Audio_Test](examples/esp-idf/06_Audio_Test/README_ZH.md) | ES8311 麦克风到扬声器分段回环 |
| [07_LVGL_Test](examples/esp-idf/07_LVGL_Test/README_ZH.md) | LVGL 9.5 官方 Widgets Demo |

### Arduino

| 示例 | 功能 |
| --- | --- |
| [Brightness_Test](examples/arduino/examples/Brightness_Test/) | 全屏白色亮度扫描。 |
| [Display_Test](examples/arduino/examples/Display_Test/README_ZH.md) | 在 CO5300 AMOLED 上循环显示彩条和纯色。 |
| [IMU_Test](examples/arduino/examples/IMU_Test/README_ZH.md) | 读取 QMI8658 的加速度和角速度。 |
| [RTC_Test](examples/arduino/examples/RTC_Test/README_ZH.md) | 读取 PCF85063 实时时钟的日期和时间。 |
| [SD_Test](examples/arduino/examples/SD_Test/README_ZH.md) | 通过 SPI 挂载 microSD 卡并测试文件读写。 |
| [Bat_Test](examples/arduino/examples/Bat_Test/README_ZH.md) | 读取 AXP2101 电源管理芯片的电池和充电信息。 |
| [Audio_Test](examples/arduino/examples/Audio_Test/README_ZH.md) | ES8311 录音 2 秒、回放 2 秒，采样格式为 24 kHz、PCM16。 |
| [LVGL_Test](examples/arduino/examples/LVGL_Test/README_ZH.md) | LVGL 9.5 官方 Widgets Demo，包含 Profile、Analytics 和 Shop 三个标签页。 |

## 🛠️ 开发环境

| 框架 | 配置版本 | 示例数 |
| --- | --- | ---: |
| ESP-IDF | `v5.5.6`, `v6.0.3` | 7 |
| Arduino-ESP32 | `3.3.10` | 8 |

## 📚 资料

- [原理图 (PDF)](hardware/schematic/ESP32-C5-Touch-AMOLED-1.8-schematic.pdf)

- [ESP32-C5 数据手册](https://documentation.espressif.com/esp32-c5_datasheet_en.pdf)
- [ESP-IDF 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/stable/esp32c5/)
- [Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/)

## 🤝 支持

- [微雪技术支持](https://service.waveshare.com/)

## 📄 许可证

仓库采用 MIT 许可证，详见 [LICENSE](LICENSE)。随附组件保留各自的许可声明。
