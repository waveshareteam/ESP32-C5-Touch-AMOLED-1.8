# Firmware

[English](README.md) | [简体中文](README_ZH.md)

Factory firmware tested on ESP32-C5-Touch-AMOLED-1.8. The merged image is flashed from `0x0`.

| File | Purpose | Flash offset |
| --- | --- | --- |
| [`ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin`](ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin) | Factory firmware, boots directly to the desktop. | `0x0` |
| [`ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261221.bin`](ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261221.bin) | Previous factory firmware, 8,580,095 bytes, SHA-256 `bde142e44f1ca497f87200c257bf784e4dac1843f45398177909719738d61fe2`. | `0x0` |

```powershell
python -m esptool --chip esp32c5 --port COMx write_flash 0x0 ESP32-C5-Touch-AMOLED-1.8_FactoryOnly_20261222.bin
```

The source is in [`examples/factory`](../examples/factory/).
