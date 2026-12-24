# 06_Audio_Test

[English](README.md) | [简体中文](README_ZH.md)

24 kHz PCM16, 18 dB mic gain, volume 100. REC 2s records with the amplifier off. PLAY 2s plays the recording. Repeats with peak, mean absolute level and clipping counts.

[main.c](main/main.c) · [Audio_Test.c](main/Audio_Test.c)

This standalone ESP32-C5 project includes local board drivers. The first build downloads managed components. Open this folder in an ESP-IDF v5.5.6 terminal and replace COMx with your serial port.

```powershell
idf.py build
idf.py -p COMx flash monitor
```
