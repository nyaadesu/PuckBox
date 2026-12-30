#include "config_service.hpp"

#include <atomic>
#include <cstring>

#include "host/ble_hs.h"
#include "nvs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "event_log.hpp"
#include "settings_window.hpp"
#include "settings_wire.hpp"

using namespace puckbox;

// 7b1d0001-5a0e-4c8f-9d52-2f6c1e9b4a70 (service) and ...0002 (settings). The page uses the same two.
#define PUCK_UUID(n) \
    BLE_UUID128_INIT(0x70, 0x4A, 0x9B, 0x1E, 0x6C, 0x2F, 0x52, 0x9D, 0x8F, 0x4C, 0x0E, 0x5A, n, 0x00, 0x1D, 0x7B)
static const ble_uuid128_t SERVICE = PUCK_UUID(0x01), VALUE = PUCK_UUID(0x02);
static constexpr const char *NAME = "PuckBox";

static Settings *settings;
static std::atomic<uint16_t> peer{BLE_HS_CONN_HANDLE_NONE};
static std::atomic<bool> unsaved;
static std::atomic<bool> open_wanted;
static SettingsWindow window;

static void load()
{
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READONLY, &h) != ESP_OK)
        return;
    uint8_t data[SETTINGS_SIZE];
    size_t size = sizeof data;
    if (nvs_get_blob(h, "settings", data, &size) == ESP_OK && !decode(data, size, *settings))
        log_event("settings: saved ones not understood, using the defaults");
    nvs_close(h);
}

static void save()
{
    uint8_t data[SETTINGS_SIZE];
    encode(*settings, data);
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_blob(h, "settings", data, sizeof data);
    nvs_commit(h);
    nvs_close(h);
}

// Read: the settings. Write: new settings, or the single byte 0 for the defaults.
static int access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer) // only the connection made while the window was open
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        uint8_t data[SETTINGS_SIZE];
        encode(*settings, data);
        return os_mbuf_append(ctxt->om, data, sizeof data) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    }
    uint8_t data[SETTINGS_SIZE];
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, data, sizeof data, &size))
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (size == 1 && data[0] == 0)
        *settings = Settings{};
    else if (!decode(data, size, *settings))
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    unsaved = true; // the main loop writes flash, not the Bluetooth task
    return 0;
}

void config_begin(Settings &s)
{
    settings = &s;
    load();
}

void config_register()
{
    static ble_gatt_chr_def chars[2] = {};
    chars[0].uuid = &VALUE.u;
    chars[0].access_cb = access;
    chars[0].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE;
    static ble_gatt_svc_def services[2] = {};
    services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    services[0].uuid = &SERVICE.u;
    services[0].characteristics = chars;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(NAME);
    ESP_ERROR_CHECK(ble_gatts_count_cfg(services));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(services));
}

static int gap_event(ble_gap_event *event, void *)
{
    if (event->type == BLE_GAP_EVENT_CONNECT && !event->connect.status) {
        const uint16_t conn = event->connect.conn_handle;
        peer = conn;
        log_event("settings: page connected");
        // A slow link leaves the radio to the controller.
        ble_gap_upd_params p = {};
        p.itvl_min = 24; // 30 ms
        p.itvl_max = 40; // 50 ms
        p.supervision_timeout = 400;
        ble_gap_update_params(conn, &p);
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT && event->disconnect.conn.conn_handle == peer) {
        peer = BLE_HS_CONN_HANDLE_NONE;
        log_event("settings: page gone");
    }
    return 0;
}

static void advertise()
{
    ble_hs_adv_fields fields = {};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &SERVICE;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    fields.name = reinterpret_cast<const uint8_t *>(NAME);
    fields.name_len = std::strlen(NAME);
    fields.name_is_complete = 1;
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = params.itvl_max = 160; // 100 ms
    int rc = ble_gap_adv_set_fields(&fields);
    if (!rc)
        rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, BLE_HS_FOREVER, &params, gap_event, nullptr);
    static int failures;
    if (rc && failures++ < 8)
        log_event("settings: could not advertise, %d", rc);
}

void config_open() { open_wanted = true; }

void config_reset()
{
    *settings = Settings{};
    unsaved = true;
    log_event("settings: back to the defaults");
}

bool config_is_open() { return window.is_open(); }

void config_tick(uint32_t now_ms, bool radio_busy)
{
    static bool advertising;
    if (open_wanted.exchange(false)) {
        window.open(now_ms);
        log_event("settings: open");
    }
    const bool was_open = window.is_open();
    const bool connected = peer != BLE_HS_CONN_HANDLE_NONE;
    const bool open = window.tick(now_ms, connected);
    if (was_open && !open) {
        log_event("settings: closed");
        if (connected)
            ble_gap_terminate(peer, BLE_ERR_REM_USER_CONN_TERM);
    }
    if (radio_busy) {
        advertising = false; // the wake signal has taken the advertiser over
    } else if (open && !connected) {
        if (!advertising || !ble_gap_adv_active())
            advertise(), advertising = true;
    } else if (advertising) {
        ble_gap_adv_stop();
        advertising = false;
    }
    if (unsaved.exchange(false))
        save();
}
