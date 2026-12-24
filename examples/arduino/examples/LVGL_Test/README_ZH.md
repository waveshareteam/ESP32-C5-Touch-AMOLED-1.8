# LVGL 9.5 Widgets Demo · ESP32-C5 Touch AMOLED 1.8

LVGL 9.5 官方 Widgets Demo，包含 Profile、Analytics 和 Shop 三个标签页。 启动后调用 `lv_demo_widgets()`，可点击标签页、滚动页面和操作控件。

`src/demos` 包含 LVGL 9.5.0 官方 Widgets 源码和图片，已调整头文件路径，并在 368 像素宽的屏幕上使用官方小屏布局，避免联系方式和按钮被截断。刷新回调在 QSPI 传输前交换 RGB565 高低字节。请保留该目录，无需再次复制 demos。

CO5300 使用 368 × 448 RGB565，触摸控制器通过 I²C 地址 0x15 轮询。两个 16 行片内 DMA 缓冲区合计 23 KiB。刷新窗口对齐到偶数像素，等待 DMA 完成后复用缓冲区。画面正常但触摸无响应时，检查串口中的 Touch 0x15 提示。

已安装 LVGL 9.5.0 时可直接使用当前草图簿。也可将草图簿设为 `examples/arduino` 使用随附的 LVGL 库。请保留草图目录中的 `lv_conf.h` 和 `build_opt.h`，无需在全局库目录添加配置文件。选择 ESP32C5 Dev Module、16 MB Flash、16M Flash (3MB APP/9.9MB FATFS)、USB CDC On Boot Enabled，打开 LVGL_Test.ino 上传。串口波特率 115200。

PSRAM 可关闭。开启时串口显示容量和 128 KiB 两组数据的读写自检结果。PASS 仅说明抽测区域通过，不覆盖全容量和 DMA。若出现 MSPI Timing 启动日志，请参考 [Espressif 说明](https://github.com/espressif/arduino-esp32/issues/12587)。测试 Audio_Test、Display_Test、Brightness_Test 时需重新启用 PSRAM。
