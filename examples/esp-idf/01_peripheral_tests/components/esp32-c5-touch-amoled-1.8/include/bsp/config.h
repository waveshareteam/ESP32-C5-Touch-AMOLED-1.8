#pragma once

#if !defined(BSP_CONFIG_NO_GRAPHIC_LIB)
#define BSP_CONFIG_NO_GRAPHIC_LIB (1)
#endif

/* ── I2C defaults ───────────────────────────────────────────────── */
#define BSP_IO_EXPANDER_I2C_ADDRESS 0x20
#define BSP_TOUCH_I2C_ADDRESS 0x15
#define BSP_RTC_I2C_ADDRESS 0x51
#define BSP_IMU_I2C_ADDRESS 0x6B

#if defined(CONFIG_BSP_I2C_NUM)
#define BSP_CONFIG_I2C_NUM CONFIG_BSP_I2C_NUM
#elif !defined(BSP_CONFIG_I2C_NUM)
#define BSP_CONFIG_I2C_NUM (0)
#endif

#if defined(CONFIG_BSP_I2C_CLK_SPEED_HZ)
#define BSP_CONFIG_I2C_CLK_SPEED_HZ CONFIG_BSP_I2C_CLK_SPEED_HZ
#elif !defined(BSP_CONFIG_I2C_CLK_SPEED_HZ)
#define BSP_CONFIG_I2C_CLK_SPEED_HZ (400000)
#endif

#if defined(CONFIG_BSP_FEATURE_I2C_READ)
#define BSP_FEATURE_I2C_READ CONFIG_BSP_FEATURE_I2C_READ
#elif !defined(BSP_FEATURE_I2C_READ)
#define BSP_FEATURE_I2C_READ (1)
#endif

#if defined(CONFIG_BSP_I2S_NUM)
#define BSP_CONFIG_I2S_NUM CONFIG_BSP_I2S_NUM
#elif !defined(BSP_CONFIG_I2S_NUM)
#define BSP_CONFIG_I2S_NUM (0)
#endif

/* ── Audio defaults ─────────────────────────────────────────────── */
#if defined(CONFIG_BSP_AUDIO_USE_MCLK)
#define BSP_AUDIO_USE_MCLK CONFIG_BSP_AUDIO_USE_MCLK
#elif !defined(BSP_AUDIO_USE_MCLK)
#define BSP_AUDIO_USE_MCLK (0)
#endif

#define BSP_AUDIO_INPUT_SAMPLE_RATE_HZ (24000)
#define BSP_AUDIO_OUTPUT_SAMPLE_RATE_HZ (24000)

/* ── Display defaults ───────────────────────────────────────────────── */
#define BSP_LCD_H_RES 368
#define BSP_LCD_V_RES 448
#define BSP_LCD_BITS_PER_PIXEL 16
#define BSP_LCD_MAX_TRANSFER_BYTES (BSP_LCD_H_RES * BSP_LCD_V_RES * 1.5)
#define BSP_DISPLAY_PANEL_X_GAP 0x10
