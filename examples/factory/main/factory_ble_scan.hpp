#pragma once

#include "esp_err.h"

// Count distinct advertising addresses in a single passive BLE scan.
esp_err_t factory_ble_scan(unsigned &count, bool &overflow);
