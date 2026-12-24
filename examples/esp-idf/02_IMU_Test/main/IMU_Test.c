#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"
#include "driver/i2c_master.h"
#include "bsp/esp-bsp.h"
#include "IMU_Test.h"

/* ── QMI8658 register map ─────────────────────────────────────────── */
#define QMI8658_REG_WHO_AM_I   0x00
#define QMI8658_REG_CTRL1      0x02
#define QMI8658_REG_CTRL2      0x03
#define QMI8658_REG_CTRL3      0x04
#define QMI8658_REG_CTRL7      0x08
#define QMI8658_REG_TEMP_L     0x33
#define QMI8658_REG_AX_L       0x35   /* auto-increment: AX..AZ, 6 bytes */
#define QMI8658_REG_GX_L       0x3B   /* auto-increment: GX..GZ, 6 bytes */

#define QMI8658_CHIP_ID        0x05

static const char *TAG = "IMU_Test";

typedef struct {
    uint8_t  chip_id;
    int16_t  accel_x;
    int16_t  accel_y;
    int16_t  accel_z;
    int16_t  gyro_x;
    int16_t  gyro_y;
    int16_t  gyro_z;
    int16_t  temp_raw;
} imu_info_t;

static i2c_master_dev_handle_t imu_i2c_dev = NULL;

static esp_err_t imu_read_regs(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(imu_i2c_dev, &reg, 1, buf, len, 100);
}

static esp_err_t imu_write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t write_buf[2] = {reg, value};
    return i2c_master_transmit(imu_i2c_dev, write_buf, sizeof(write_buf), 100);
}

static esp_err_t imu_init(void)
{
    if (imu_i2c_dev != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    ESP_RETURN_ON_FALSE(bus != NULL, ESP_FAIL, TAG, "I2C bus unavailable");

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x6B,
        .scl_speed_hz = BSP_CONFIG_I2C_CLK_SPEED_HZ,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dev_cfg, &imu_i2c_dev),
                        TAG, "add QMI8658 device failed");

    uint8_t id;
    ESP_RETURN_ON_ERROR(imu_read_regs(QMI8658_REG_WHO_AM_I, &id, 1), TAG, "read chip ID");
    ESP_RETURN_ON_FALSE(id == QMI8658_CHIP_ID, ESP_ERR_NOT_FOUND, TAG, "unexpected ID 0x%02x", id);
    ESP_RETURN_ON_ERROR(imu_write_reg(QMI8658_REG_CTRL7, 0), TAG, "disable before setup");
    /* CTRL1: enable register address auto-increment */
    ESP_RETURN_ON_ERROR(imu_write_reg(QMI8658_REG_CTRL1, 0x60), TAG, "CTRL1");
    /* CTRL2: accel ODR 500 Hz, ±4 g */
    ESP_RETURN_ON_ERROR(imu_write_reg(QMI8658_REG_CTRL2, 0x14), TAG, "CTRL2");
    /* CTRL3: gyro ODR 448.4 Hz, ±512 dps */
    ESP_RETURN_ON_ERROR(imu_write_reg(QMI8658_REG_CTRL3, 0x54), TAG, "CTRL3");
    /* CTRL7: enable accelerometer + gyroscope */
    ESP_RETURN_ON_ERROR(imu_write_reg(QMI8658_REG_CTRL7, 0x03), TAG, "CTRL7");

    vTaskDelay(pdMS_TO_TICKS(10));
    return ESP_OK;
}

static esp_err_t imu_get_info(imu_info_t *info)
{
    ESP_RETURN_ON_FALSE(info != NULL, ESP_ERR_INVALID_ARG, TAG, "null info");

    uint8_t id = 0;
    ESP_RETURN_ON_ERROR(imu_read_regs(QMI8658_REG_WHO_AM_I, &id, 1), TAG, "read chip id");
    info->chip_id = id;

    uint8_t accel[6] = {0};
    ESP_RETURN_ON_ERROR(imu_read_regs(QMI8658_REG_AX_L, accel, sizeof(accel)), TAG, "read accel");
    info->accel_x = (int16_t)((accel[1] << 8) | accel[0]);
    info->accel_y = (int16_t)((accel[3] << 8) | accel[2]);
    info->accel_z = (int16_t)((accel[5] << 8) | accel[4]);

    uint8_t gyro[6] = {0};
    ESP_RETURN_ON_ERROR(imu_read_regs(QMI8658_REG_GX_L, gyro, sizeof(gyro)), TAG, "read gyro");
    info->gyro_x = (int16_t)((gyro[1] << 8) | gyro[0]);
    info->gyro_y = (int16_t)((gyro[3] << 8) | gyro[2]);
    info->gyro_z = (int16_t)((gyro[5] << 8) | gyro[4]);

    uint8_t temp[2] = {0};
    ESP_RETURN_ON_ERROR(imu_read_regs(QMI8658_REG_TEMP_L, temp, sizeof(temp)), TAG, "read temp");
    info->temp_raw = (int16_t)((temp[1] << 8) | temp[0]);

    return ESP_OK;
}

void imu_device_run(void)
{
    ESP_ERROR_CHECK(bsp_board_init());
    ESP_ERROR_CHECK(imu_init());

    while (true) {
        imu_info_t imu = {0};
        esp_err_t ret = imu_get_info(&imu);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "QMI8658 read failed: %s", esp_err_to_name(ret));
        } else {
            ESP_LOGI(TAG, "=== QMI8658 (id=0x%02X %s) ===",
                     imu.chip_id, imu.chip_id == QMI8658_CHIP_ID ? "OK" : "MISMATCH");
            ESP_LOGI(TAG, "accel: X=%.3f Y=%.3f Z=%.3f g",
                     imu.accel_x / 8192.0, imu.accel_y / 8192.0, imu.accel_z / 8192.0);
            ESP_LOGI(TAG, "gyro : X=%.3f Y=%.3f Z=%.3f dps",
                     imu.gyro_x / 64.0, imu.gyro_y / 64.0, imu.gyro_z / 64.0);
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
