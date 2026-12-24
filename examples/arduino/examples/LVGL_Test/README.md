# LVGL 9.5 Widgets Demo · ESP32-C5 Touch AMOLED 1.8

Official LVGL 9.5 Widgets Demo with Profile, Analytics and Shop tabs. The sketch calls `lv_demo_widgets()`. Tap the tabs, scroll and use the controls.

Keep the bundled LVGL 9.5.0 sources and images in `src/demos`. Include paths are adapted for Arduino. The 368 px panel uses the official small layout to fit contact details and buttons. The flush callback swaps RGB565 bytes before QSPI transfer. No additional demo copy is needed.

CO5300 uses 368 × 448 RGB565. Touch is polled at I²C address 0x15. Two 16-line internal DMA buffers use 23 KiB in total. Refresh windows use even alignment and buffer reuse waits for DMA completion. If the screen renders but touch fails, check the serial log for Touch 0x15.

Use an installed LVGL 9.5.0 or set the sketchbook to `examples/arduino` to use the bundled library. Keep `lv_conf.h` and `build_opt.h` in the sketch directory. No global configuration file is required. Select ESP32C5 Dev Module, 16 MB flash, 16M Flash (3MB APP/9.9MB FATFS), USB CDC On Boot Enabled. Upload LVGL_Test.ino and monitor at 115200 baud.

PSRAM is optional. When enabled, the serial log includes capacity and a two-pattern 128 KiB read/write check. PASS covers the sampled region only, excluding DMA. See [Espressif's explanation](https://github.com/espressif/arduino-esp32/issues/12587) for the MSPI Timing startup log. Re-enable PSRAM for Audio_Test, Display_Test and Brightness_Test.
