#include "factory_ble_scan.hpp"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"

namespace {
constexpr char TAG[] = "factory_ble";
constexpr unsigned SCAN_MS = 3000;
constexpr unsigned START_TIMEOUT_MS = 2500;
constexpr unsigned MAX_DEVICES = 256;
constexpr EventBits_t SCAN_STARTED = BIT0;
constexpr EventBits_t SCAN_ENDED = BIT1;
constexpr EventBits_t HOST_EXITED = BIT2;

StaticEventGroup_t event_storage;
EventGroupHandle_t events;
ble_addr_t seen[MAX_DEVICES];
unsigned found;
bool more_devices;
bool cleanup_failed;
int scan_status;

void finish_scan(int status)
{
    scan_status = status;
    xEventGroupSetBits(events, SCAN_ENDED);
}

int scan_event(ble_gap_event *event, void *)
{
    if (event->type == BLE_GAP_EVENT_DISC) {
        const auto &address = event->disc.addr;
        for (unsigned i = 0; i < found; ++i) {
            if (ble_addr_cmp(&seen[i], &address) == 0) return 0;
        }
        if (found < MAX_DEVICES) seen[found++] = address;
        else more_devices = true;
    } else if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        finish_scan(event->disc_complete.reason);
    }
    return 0;
}

void host_synced()
{
    uint8_t own_addr_type = 0;
    int status = ble_hs_util_ensure_addr(0);
    if (!status) status = ble_hs_id_infer_auto(0, &own_addr_type);
    if (!status) {
        ble_gap_disc_params params{};
        params.passive = 1;
        params.filter_duplicates = 1;
        // IDF 5.5.5 does not service the GAP expiry timer in an observer-only build.
        status = ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &params, scan_event, nullptr);
    }
    if (status) finish_scan(status);
    else xEventGroupSetBits(events, SCAN_STARTED);
}

void host_task(void *)
{
    nimble_port_run();
    xEventGroupSetBits(events, HOST_EXITED);
    vTaskDelete(nullptr);
}

esp_err_t wait_for_scan()
{
    const auto ready = xEventGroupWaitBits(events, SCAN_STARTED | SCAN_ENDED, pdTRUE, pdFALSE,
                                          pdMS_TO_TICKS(START_TIMEOUT_MS));
    if (!(ready & (SCAN_STARTED | SCAN_ENDED))) {
        ESP_LOGW(TAG, "BLE scan did not start before timeout");
        return ESP_ERR_TIMEOUT;
    }
    if (!(ready & SCAN_ENDED)) {
        const auto ended = xEventGroupWaitBits(events, SCAN_ENDED, pdTRUE, pdTRUE,
                                              pdMS_TO_TICKS(SCAN_MS));
        if (!(ended & SCAN_ENDED)) {
            const int status = ble_gap_disc_cancel();
            if (status == 0) return ESP_OK;
            ESP_LOGW(TAG, "BLE scan stop failed: %d", status);
            return ESP_FAIL;
        }
    }
    ESP_LOGW(TAG, "BLE scan ended before the sampling window completed: %d", scan_status);
    return ESP_FAIL;
}
} // namespace

esp_err_t factory_ble_scan(unsigned &count, bool &overflow)
{
    count = 0;
    overflow = false;
    if (cleanup_failed) return ESP_ERR_INVALID_STATE;
    if (!events) events = xEventGroupCreateStatic(&event_storage);
    xEventGroupClearBits(events, SCAN_STARTED | SCAN_ENDED | HOST_EXITED);
    found = 0;
    more_devices = false;
    scan_status = 0;

    auto error = nimble_port_init();
    if (error != ESP_OK) return error;
    ble_hs_cfg.sync_cb = host_synced;
    if (xTaskCreate(host_task, "factory_ble", CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
                    nullptr, configMAX_PRIORITIES - 4, nullptr) != pdPASS) {
        cleanup_failed = nimble_port_deinit() != ESP_OK;
        return ESP_ERR_NO_MEM;
    }

    error = wait_for_scan();

    // Host stop also cancels any discovery still in progress after a timeout.
    const int stopped = nimble_port_stop();
    if (stopped || !(xEventGroupWaitBits(events, HOST_EXITED, pdTRUE, pdTRUE,
                                       pdMS_TO_TICKS(1000)) & HOST_EXITED)) {
        cleanup_failed = true;
        ESP_LOGE(TAG, "NimBLE host shutdown failed: %d", stopped);
        return ESP_ERR_INVALID_STATE;
    }
    const auto deinitialized = nimble_port_deinit();
    cleanup_failed = deinitialized != ESP_OK;
    if (error != ESP_OK) return error;
    if (cleanup_failed) return deinitialized;
    count = found;
    overflow = more_devices;
    return ESP_OK;
}
