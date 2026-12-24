/* ESP32-C5-Touch-AMOLED-1.8: record first, then play.
 * Uses the bundled Espressif codec driver; no third-party Arduino library.
 */
#include <Arduino.h>
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "src/codec/esp_codec_dev.h"
#include "src/codec/esp_codec_dev_defaults.h"
#include "src/codec/es8311_codec.h"

#define AUDIO_TEST_SAMPLE_RATE   24000
#define AUDIO_TEST_FRAME_SAMPLES 240
#define AUDIO_TEST_VOLUME        100
#define AUDIO_TEST_MIC_GAIN_DB   18.0f
#define I2C_SDA_PIN              GPIO_NUM_8
#define I2C_SCL_PIN              GPIO_NUM_9
#define I2S_DIN_PIN              GPIO_NUM_23
#define I2S_DOUT_PIN             GPIO_NUM_26
#define I2S_BCLK_PIN             GPIO_NUM_25
#define I2S_WS_PIN               GPIO_NUM_24
#define EXPANDER_ADDRESS         0x20
#define EXPANDER_OUTPUT_REG      0x01
#define EXPANDER_CONFIG_REG      0x03
#define PA_PIN_MASK              (1U << 3)
#define ES8311_RESET_REG         0x00
#define ES8311_RESET_VALUE       0x1F

static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t expander;
static i2s_chan_handle_t tx_channel, rx_channel;
static esp_codec_dev_handle_t codec;
static bool audio_ready;
static int16_t pcm[AUDIO_TEST_FRAME_SAMPLES * 2];
static int16_t *recording;
constexpr size_t frames = AUDIO_TEST_SAMPLE_RATE * 2;

static bool expander_update_bits(uint8_t reg, uint8_t mask, uint8_t value)
{
    uint8_t previous;
    esp_err_t ret = i2c_master_transmit_receive(expander, &reg, 1, &previous, 1, 100);
    if (ret == ESP_OK) {
        uint8_t command[] = {reg, uint8_t((previous & ~mask) | (value & mask))};
        ret = i2c_master_transmit(expander, command, sizeof(command), 100);
    }
    if (ret != ESP_OK) Serial.printf("TCA9554 reg 0x%02x failed: %s\n", reg, esp_err_to_name(ret));
    return ret == ESP_OK;
}

static bool set_poweramp(bool enable)
{
    return expander && expander_update_bits(EXPANDER_OUTPUT_REG, PA_PIN_MASK, enable ? PA_PIN_MASK : 0);
}

static bool check_result(int result, const char *operation)
{
    if (result == 0) return true;
    Serial.printf("%s failed: %d\n", operation, result);
    return false;
}

static void stop_audio()
{
    audio_ready = false;
    if (expander && !set_poweramp(false)) Serial.println("Cannot disable PA");
    if (codec) check_result(esp_codec_dev_close(codec), "Close codec");
    Serial.println("Audio stopped; reset the board to retry");
}

static bool init_audio()
{
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.i2c_port = I2C_NUM_0;
    bus_cfg.sda_io_num = I2C_SDA_PIN;
    bus_cfg.scl_io_num = I2C_SCL_PIN;
    bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = true;
    if (!check_result(i2c_new_master_bus(&bus_cfg, &i2c_bus), "I2C bus")) return false;
    i2c_device_config_t expander_cfg = {};
    expander_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    expander_cfg.device_address = EXPANDER_ADDRESS;
    expander_cfg.scl_speed_hz = 400000;
    if (!check_result(i2c_master_bus_add_device(i2c_bus, &expander_cfg, &expander), "TCA9554")) return false;
    // Set the output latch low before enabling P3 output; preserve other pins.
    if (!set_poweramp(false) || !expander_update_bits(EXPANDER_CONFIG_REG, PA_PIN_MASK, 0)) return false;

    i2s_chan_config_t channel_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel_cfg.auto_clear = true;
    if (!check_result(i2s_new_channel(&channel_cfg, &tx_channel, &rx_channel), "I2S channels")) return false;
    i2s_std_config_t std_cfg = {};
    std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_TEST_SAMPLE_RATE);
    std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    std_cfg.gpio_cfg.mclk = GPIO_NUM_NC;
    std_cfg.gpio_cfg.bclk = I2S_BCLK_PIN;
    std_cfg.gpio_cfg.ws = I2S_WS_PIN;
    std_cfg.gpio_cfg.dout = I2S_DOUT_PIN;
    std_cfg.gpio_cfg.din = I2S_DIN_PIN;
    if (!check_result(i2s_channel_init_std_mode(tx_channel, &std_cfg), "I2S TX init") ||
        !check_result(i2s_channel_init_std_mode(rx_channel, &std_cfg), "I2S RX init") ||
        !check_result(i2s_channel_enable(tx_channel), "I2S TX enable") ||
        !check_result(i2s_channel_enable(rx_channel), "I2S RX enable")) return false;

    audio_codec_i2s_cfg_t data_cfg = {};
    data_cfg.port = I2S_NUM_0;
    data_cfg.rx_handle = rx_channel;
    data_cfg.tx_handle = tx_channel;
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&data_cfg);
    audio_codec_i2c_cfg_t ctrl_cfg = {};
    ctrl_cfg.port = I2C_NUM_0;
    ctrl_cfg.addr = ES8311_CODEC_DEFAULT_ADDR;
    ctrl_cfg.bus_handle = i2c_bus;
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&ctrl_cfg);
    if (!data_if || !ctrl_if) {
        Serial.println("Cannot create codec interfaces");
        return false;
    }
    uint8_t reset_value = ES8311_RESET_VALUE;
    if (!check_result(ctrl_if->write_reg(ctrl_if, ES8311_RESET_REG, 1, &reset_value, 1), "ES8311 reset")) return false;
    delay(5);
    es8311_codec_cfg_t es_cfg = {};
    es_cfg.ctrl_if = ctrl_if;
    es_cfg.codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH;
    es_cfg.pa_pin = -1; // PA is managed separately through TCA9554.
    es_cfg.use_mclk = false;
    es_cfg.hw_gain.pa_voltage = 5.0f;
    es_cfg.hw_gain.codec_dac_voltage = 3.3f;
    const audio_codec_if_t *codec_if = es8311_codec_new(&es_cfg);
    if (!codec_if) {
        Serial.println("Cannot initialize ES8311");
        return false;
    }
    esp_codec_dev_cfg_t dev_cfg = {};
    dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN_OUT;
    dev_cfg.codec_if = codec_if;
    dev_cfg.data_if = data_if;
    codec = esp_codec_dev_new(&dev_cfg);
    if (!codec) {
        Serial.println("Cannot create codec device");
        return false;
    }
    esp_codec_dev_sample_info_t format = {};
    format.sample_rate = AUDIO_TEST_SAMPLE_RATE;
    format.bits_per_sample = 16;
    format.channel = 2;
    format.channel_mask = 0; // Left ADC; right is DAC reference.
    if (!check_result(esp_codec_dev_open(codec, &format), "Open codec") ||
        !check_result(esp_codec_dev_set_out_vol(codec, AUDIO_TEST_VOLUME), "Set volume") ||
        !check_result(esp_codec_dev_set_in_gain(codec, AUDIO_TEST_MIC_GAIN_DB), "Set mic gain") ||
        !check_result(esp_codec_dev_write(codec, pcm, sizeof(pcm)), "Prime silence")) return false;
    return check_result(esp_codec_dev_set_out_mute(codec, true), "Mute");
}

void setup()
{
    Serial.begin(115200);
    delay(500);
    Serial.println("Audio_Test: ES8311 record then play");
    recording = (int16_t *)ps_malloc(frames * sizeof(int16_t));
    if (!recording) Serial.println("Enable PSRAM");
    audio_ready = recording && init_audio();
    if (!audio_ready) {
        stop_audio();
        return;
    }
    Serial.printf("24000 Hz mono PCM16, volume=%d, mic gain=%.1f dB\n", AUDIO_TEST_VOLUME, AUDIO_TEST_MIC_GAIN_DB);
    Serial.println("DIN=23 DOUT=26 BCLK=25 WS=24; no MCLK; PA=TCA9554 P3");
    Serial.println("Capturing left channel, playing on both channels");
}

static bool test_cycle()
{
    // Drain stale RX data accumulated during playback with PA off.
    delay(250);
    for (int i = 0; i < 20; ++i)
        if (!check_result(esp_codec_dev_read(codec, pcm, sizeof(pcm)), "Flush RX")) return false;
    Serial.println("REC 2s");
    int peak = 0, clipped = 0;
    uint32_t sum = 0;
    for (size_t pos = 0; pos < frames; pos += AUDIO_TEST_FRAME_SAMPLES) {
        if (!check_result(esp_codec_dev_read(codec, pcm, sizeof(pcm)), "Record")) return false;
        for (size_t i = 0; i < AUDIO_TEST_FRAME_SAMPLES; ++i) {
            int sample = recording[pos + i] = pcm[2*i];
            int mag = abs(sample);
            if (mag > peak) peak = mag;
            sum += mag;
            if (mag >= 32760) ++clipped;
        }
    }
    Serial.printf("PLAY 2s peak=%d mean_abs=%u clipped=%d\n", peak, unsigned(sum / frames), clipped);
    if (!check_result(esp_codec_dev_set_out_mute(codec, false), "Unmute") || !set_poweramp(true)) return false;
    delay(30);
    for (size_t pos = 0; pos < frames; pos += AUDIO_TEST_FRAME_SAMPLES) {
        for (size_t i = 0; i < AUDIO_TEST_FRAME_SAMPLES; ++i)
            pcm[2*i] = pcm[2*i+1] = recording[pos+i];
        if (!check_result(esp_codec_dev_write(codec, pcm, sizeof(pcm)), "Play")) return false;
    }
    delay(120);
    return set_poweramp(false) && check_result(esp_codec_dev_set_out_mute(codec, true), "Mute");
}

void loop()
{
    if (!audio_ready) delay(1000);
    else if (!test_cycle()) stop_audio();
}
