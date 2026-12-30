#include "radio.hpp"

#include "config_service.hpp"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

extern "C" void ble_store_config_init(void);

static SemaphoreHandle_t synced;

static void on_sync()
{
    ble_hs_util_ensure_addr(0);
    xSemaphoreGive(synced);
}

static void host_task(void *)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void radio_begin()
{
    synced = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr; // full: replace the oldest pairing
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    config_register(); // services can only be added before the host runs
    nimble_port_freertos_init(host_task);
    xSemaphoreTake(synced, portMAX_DELAY);
}

void radio_address(uint8_t out[6])
{
    ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, out, nullptr);
}
