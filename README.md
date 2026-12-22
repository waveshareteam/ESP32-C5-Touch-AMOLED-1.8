<div align="center">
  <h1>ESP32-C5-Touch-AMOLED-1.8</h1>
  <p><strong>ESP32-C5 development board with a 1.8-inch 368 × 448 QSPI AMOLED touchscreen</strong></p>
  <p><strong>English</strong> | <a href="README_ZH.md">简体中文</a></p>
  <p>
    <a href="https://github.com/waveshareteam/ESP32-C5-Touch-Amoled-1.8/actions/workflows/build.yml"><img alt="Build" src="https://github.com/waveshareteam/ESP32-C5-Touch-Amoled-1.8/actions/workflows/build.yml/badge.svg"></a>
    <a href="https://github.com/waveshareteam/ESP32-C5-Touch-AMOLED-1.8/releases/tag/factory-v0.1.5-20261222"><img alt="Release factory-v0.1.5-20261222" src="https://img.shields.io/badge/release-factory--v0.1.5--20261222-blue"></a>
    <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MIT-blue"></a>
  </p>
  <p>
    <a href="https://www.waveshare.net/shop/ESP32-C5-Touch-AMOLED-1.8.htm">🛒 Product</a> &middot;
    <a href="firmware/">📦 Firmware</a> &middot;
    <a href="examples/esp-idf/">🧩 ESP-IDF</a> &middot;
    <a href="examples/arduino/examples/">🔧 Arduino</a> &middot;
    <a href="https://docs.waveshare.com/ESP32-C5/">📖 Documentation</a>
  </p>
  <p><img src="docs/images/ESP32-C5-Touch-Amoled-1.8-produce-01.webp" alt="ESP32-C5-Touch-AMOLED-1.8" width="500"></p>
</div>

---

## ✨ Overview

This repository provides ESP-IDF and Arduino tests covering the display, IMU, RTC, microSD, battery and audio.

| Feature | Device or interface |
| --- | --- |
| MCU | ESP32-C5HR8 |
| Memory | 16 MB Flash, 8 MB PSRAM (Quad SPI) |
| Display | 1.8″ AMOLED, 368 × 448, CO5300 (QSPI) |
| IMU / RTC | QMI8658 / PCF85063 |
| Audio / power management | ES8311 / AXP2101 |

## 📦 Quick Start

The tested factory image is a merged BIN for the ESP32-C5 and is written at `0x0`.

```powershell
python -m pip install esptool
python -m esptool --chip esp32c5 --port COMx erase_flash
python -m esptool --chip esp32c5 --port COMx write_flash 0x0 firmware/ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin
```

Replace `COMx` with the board's serial port. Erasing Flash clears existing settings and user data.

## 🧪 Examples

### ESP-IDF

| Example | Feature |
| --- | --- |
| [Onboard peripheral tests](examples/esp-idf/01_peripheral_tests/) | Six selectable tests in one project, with audio loopback enabled by default. |

### Arduino

| Example | Feature |
| --- | --- |
| [Brightness_Test](examples/arduino/examples/Brightness_Test/) | Sweep the display brightness with a full white screen. |
| [Display_Test](examples/arduino/examples/Display_Test/) | Show color bars and solid colors on the CO5300 AMOLED. |
| [IMU_Test](examples/arduino/examples/IMU_Test/) | Read acceleration and angular velocity from the QMI8658 IMU. |
| [RTC_Test](examples/arduino/examples/RTC_Test/) | Read the date and time from the PCF85063 RTC. |
| [SD_Test](examples/arduino/examples/SD_Test/) | Mount a microSD card over SPI and test file I/O. |
| [Bat_Test](examples/arduino/examples/Bat_Test/) | Read battery and charging information from the AXP2101 PMU. |
| [Audio_Test](examples/arduino/examples/Audio_Test/) | Loop microphone audio through the ES8311 to the speaker at 24 kHz with 16-bit mono samples. |

## 🛠️ Development Environment

| Framework | Configured version | Examples |
| --- | --- | ---: |
| ESP-IDF | `v5.5.6`, `v6.0.3` | 1 |
| Arduino-ESP32 | `3.3.10` | 7 |

## 📚 Resources

- [ESP32-C5 datasheet](https://documentation.espressif.com/esp32-c5_datasheet_en.pdf)
- [ESP-IDF programming guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c5/)
- [Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/)

## 🤝 Support

- [Waveshare support](https://service.waveshare.com/)

## 📄 License

MIT License. See [LICENSE](LICENSE). Bundled components carry their own license notices.
