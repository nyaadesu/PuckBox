#include "wake.hpp"

#include "esp_bt.h"
#include "host/ble_hs.h"

#include "event_log.hpp"
#include "wake_signal.hpp"

using namespace puckbox;

// Anything that connects to the wake signal (the console might) is let go at once.
static int wake_event(ble_gap_event *event, void *)
{
    if (event->type == BLE_GAP_EVENT_CONNECT && !event->connect.status) {
        log_event("wake: something connected to the signal"); // tells how fast the console answers
        ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

void wake_start(const uint8_t console[6])
{
    uint8_t data[31];
    wake_signal(console, data);
    ble_gap_adv_stop();
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = params.itvl_max = 32; // 20 ms
    // The console sleeps with the board in its dock: call as loudly as the radio can.
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P20);
    int rc = ble_gap_adv_set_data(data, sizeof data);
    if (!rc)
        rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, BLE_HS_FOREVER, &params, wake_event, nullptr);
    log_event("wake: signal %s (%d)", rc ? "failed" : "on air", rc);
}

void wake_stop()
{
    ble_gap_adv_stop();
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P9); // the default again
}
