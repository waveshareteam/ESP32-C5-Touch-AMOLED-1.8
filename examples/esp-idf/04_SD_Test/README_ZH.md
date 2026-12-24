# 04_SD_Test

[English](README.md) | [简体中文](README_ZH.md)

插入 FAT 格式的 TF 卡。挂载后创建 SDTEST.TMP，写入、读回、逐字节比对，再删除临时文件并卸载。成功输出 SD write/read verified。同名文件已存在时停止写入。

[main.c](main/main.c) · [SD_Test.c](main/SD_Test.c)

本目录是独立的 ESP32-C5 工程，包含本地板级驱动。首次构建需联网下载托管组件。在 ESP-IDF v5.5.6 终端进入本目录，将 COMx 替换为开发板端口。

```powershell
idf.py build
idf.py -p COMx flash monitor
```
