# 固件

[English](README.md) | [简体中文](README_ZH.md)

ESP32-C5-Touch-AMOLED-1.8 实测出厂固件，合并镜像从 `0x0` 烧录。

| 文件 | 用途 | 烧录偏移 |
| --- | --- | --- |
| [`ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin`](ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin) | 出厂固件，开机直接进入桌面。 | `0x0` |
| [`ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261221.bin`](ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261221.bin) | 上一版出厂固件，8,580,095 字节，SHA-256 `bde142e44f1ca497f87200c257bf784e4dac1843f45398177909719738d61fe2`。 | `0x0` |

```powershell
python -m esptool --chip esp32c5 --port COMx write_flash 0x0 ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin
```

源码位于 [`examples/factory`](../examples/factory/)。
