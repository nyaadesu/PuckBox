#include "config_service.hpp"

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "esp_app_desc.h"
#include "esp_core_dump.h"
#include "esp_system.h"
#include "host/ble_hs.h"
#include "nvs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "bluetooth.hpp"
#include "event_log.hpp"
#include "event_stream.hpp"
#include "profiles.hpp"
#include "settings_window.hpp"
#include "settings_wire.hpp"
#include "updater.hpp"

using namespace puckbox;

// 7b1d0001-5a0e-4c8f-9d52-2f6c1e9b4a70 (service), ...0002 (settings), ...0003 (events: what the board has to say,
// and switching debugging on), ...0004 (firmware updates), ...0005 (paired controllers)
// ...0006 (mouse test) and ...0007 (controller type over USB). The page uses the same.
#define PUCK_UUID(n) \
    BLE_UUID128_INIT(0x70, 0x4A, 0x9B, 0x1E, 0x6C, 0x2F, 0x52, 0x9D, 0x8F, 0x4C, 0x0E, 0x5A, n, 0x00, 0x1D, 0x7B)
static const ble_uuid128_t SERVICE = PUCK_UUID(0x01), VALUE = PUCK_UUID(0x02), EVENTS = PUCK_UUID(0x03),
                           UPDATE = PUCK_UUID(0x04), CONTROLLERS = PUCK_UUID(0x05),
                           MOUSE = PUCK_UUID(0x06), MODE = PUCK_UUID(0x07);
static constexpr const char *NAME = "PuckBox";

static std::atomic<uint16_t> peer{BLE_HS_CONN_HANDLE_NONE};
static std::atomic<bool> toggle_wanted;
static std::atomic<uint8_t> mouse; // a MouseMode
static std::atomic<bool> mouse_unsaved;
static std::atomic<uint8_t> usb_mode; // a UsbMode
static std::atomic<bool> usb_mode_unsaved;
static SettingsWindow window;
static uint8_t kept; // as in flash: whether settings were left open
static constexpr uint32_t BLINK_MS = 120000; // the light shows that the button opened them for this long
static bool blinking;
static uint32_t blink_since;

// Events. The flags are set by the Bluetooth task; the rest belongs to the main loop.
static uint16_t events_handle;
static std::atomic<bool> listening, debugging, debug_started, was_reset;
static LineOut out;
static char status[LineOut::MAX];
static bool status_due;
static const char *closing;   // why, while the page is being told
static bool told_closing;
static uint32_t closing_at;
static uint32_t log_line;
static int crash_line;

// Updates. The data is written by the Bluetooth task; checking it and restarting belong to the main loop.
enum Command : uint8_t { BEGIN = 1, DATA, END, ABORT };
static std::atomic<bool> updating, finish_wanted, installed, hello;
static std::atomic<const char *> update_error;
static uint32_t installed_at;

// In flash: the shared settings as before, each controller's own under its address, and what kind it is.
static void key_of(const ControllerId &id, char (&key)[13])
{
    std::snprintf(key, sizeof key, "%02x%02x%02x%02x%02x%02x", id[5], id[4], id[3], id[2], id[1], id[0]);
}

class FlashStore : public SettingsStore {
    bool load(const Owner &owner, Settings &out) override
    {
        char key[13] = "settings";
        if (owner)
            key_of(*owner, key);
        nvs_handle_t h;
        if (nvs_open(owner ? "profiles" : "puckbox", NVS_READONLY, &h) != ESP_OK)
            return false;
        uint8_t data[SETTINGS_SIZE];
        size_t size = sizeof data;
        const bool found = nvs_get_blob(h, key, data, &size) == ESP_OK;
        nvs_close(h);
        const bool good = found && decode(data, size, out);
        if (found && !good)
            log_event("settings: saved ones not understood, using others");
        return good;
    }

    void save(const Owner &owner, const Settings &s) override
    {
        char key[13] = "settings";
        if (owner)
            key_of(*owner, key);
        uint8_t data[SETTINGS_SIZE];
        encode(s, data);
        nvs_handle_t h;
        if (nvs_open(owner ? "profiles" : "puckbox", NVS_READWRITE, &h) != ESP_OK)
            return;
        nvs_set_blob(h, key, data, sizeof data);
        nvs_commit(h);
        nvs_close(h);
    }

    void erase(const ControllerId &id) override
    {
        char key[13];
        key_of(id, key);
        for (const char *space : {"profiles", "names"}) {
            nvs_handle_t h;
            if (nvs_open(space, NVS_READWRITE, &h) != ESP_OK)
                continue;
            nvs_erase_key(h, key);
            nvs_commit(h);
            nvs_close(h);
        }
    }

    void erase_all() override
    {
        nvs_handle_t h;
        if (nvs_open("profiles", NVS_READWRITE, &h) == ESP_OK) {
            nvs_erase_all(h);
            nvs_commit(h);
            nvs_close(h);
        }
        if (nvs_open("puckbox", NVS_READWRITE, &h) == ESP_OK) {
            nvs_erase_key(h, "settings");
            nvs_commit(h);
            nvs_close(h);
        }
    }
};
static FlashStore store;
static Profiles *profiles;
static std::mutex profiles_lock; // the Bluetooth task and the main loop both use them
static std::atomic<bool> controllers_changed;

static void save_name(const ControllerId &id, const char *name)
{
    char key[13], old[32];
    key_of(id, key);
    size_t size = sizeof old;
    nvs_handle_t h;
    if (nvs_open("names", NVS_READWRITE, &h) != ESP_OK)
        return;
    if (nvs_get_str(h, key, old, &size) != ESP_OK || std::strcmp(old, name)) {
        nvs_set_str(h, key, name);
        nvs_commit(h);
    }
    nvs_close(h);
}

static void save_mouse()
{
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u8(h, "mouse", mouse);
    nvs_commit(h);
    nvs_close(h);
}

static void save_usb_mode()
{
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u8(h, "usbmode", usb_mode);
    nvs_commit(h);
    nvs_close(h);
}

static void set_pace(uint16_t conn, uint16_t min, uint16_t max) // in 1.25 ms units
{
    ble_gap_upd_params p = {};
    p.itvl_min = min;
    p.itvl_max = max;
    p.supervision_timeout = 400;
    ble_gap_update_params(conn, &p);
}

// A slow link leaves the radio to the controller; an update wants a quicker one.
static void calm(uint16_t conn) { set_pace(conn, 24, 40); }
static void hurry(uint16_t conn) { set_pace(conn, 12, 12); }

// Write: BEGIN, size (4 bytes, low first), signature; then DATA, bytes; then END. ABORT gives up.
static int update_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer)
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    static uint8_t data[512];
    uint16_t size = 0;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR || ble_hs_mbuf_to_flat(ctxt->om, data, sizeof data, &size) || !size)
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (finish_wanted || installed)
        return BLE_ATT_ERR_UNLIKELY;
    const char *error = nullptr;
    if (data[0] == BEGIN && size == 5 + UPDATE_SIGNATURE) {
        const uint32_t total = data[1] | data[2] << 8 | data[3] << 16 | static_cast<uint32_t>(data[4]) << 24;
        error = update_begin(total, *reinterpret_cast<const uint8_t (*)[UPDATE_SIGNATURE]>(data + 5));
        if (!error)
            hurry(conn);
    } else if (data[0] == DATA) {
        error = update_data(data + 1, size - 1);
    } else if (data[0] == END) {
        finish_wanted = true;
    } else if (data[0] == ABORT) {
        update_abort();
        calm(conn);
    } else {
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    }
    updating = update_running();
    if (!error)
        return 0;
    update_error = error;
    calm(conn);
    return BLE_ATT_ERR_UNLIKELY;
}

// Write: 1 to be sent the log, crash details and live numbers, 0 to stop.
static int events_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer)
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    uint8_t on = 0;
    uint16_t size = 0;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR || ble_hs_mbuf_to_flat(ctxt->om, &on, 1, &size) || size != 1 || on > 1)
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    if (on && !debugging)
        debug_started = true;
    debugging = on;
    return 0;
}

// Read: how many are paired, then for each its address (6 bytes), 1 if connected, the length of its kind's name
// and the name (empty until it has connected once). Write: 1 and an address to work on that one's settings, 2 and an
// address to unpair it.
static int controllers_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer)
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        PairedController paired[CONFIG_BT_NIMBLE_MAX_BONDS];
        const uint8_t n = ble_paired(paired, CONFIG_BT_NIMBLE_MAX_BONDS);
        if (os_mbuf_append(ctxt->om, &n, 1))
            return BLE_ATT_ERR_INSUFFICIENT_RES;
        nvs_handle_t h = 0;
        const bool names = nvs_open("names", NVS_READONLY, &h) == ESP_OK;
        int rc = 0;
        for (int i = 0; i < n && !rc; i++) {
            ControllerId id;
            std::copy_n(paired[i].id, 6, id.begin());
            char key[13], name[32] = "";
            key_of(id, key);
            size_t size = sizeof name;
            if (names && nvs_get_str(h, key, name, &size) != ESP_OK)
                name[0] = 0;
            const uint8_t head[2] = {paired[i].connected, static_cast<uint8_t>(std::strlen(name))};
            if (os_mbuf_append(ctxt->om, id.data(), 6) || os_mbuf_append(ctxt->om, head, 2) ||
                os_mbuf_append(ctxt->om, name, head[1]))
                rc = BLE_ATT_ERR_INSUFFICIENT_RES;
        }
        if (names)
            nvs_close(h);
        return rc;
    }
    uint8_t data[7];
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, data, sizeof data, &size) || size != 7 || data[0] < 1 || data[0] > 2)
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    ControllerId id;
    std::copy_n(data + 1, 6, id.begin());
    const std::lock_guard<std::mutex> guard(profiles_lock);
    if (data[0] == 1) {
        profiles->choose(id);
    } else {
        profiles->forget(id);
        ble_unpair(id.data());
    }
    return 0;
}

// Read or write one byte, a MouseMode.
static int mouse_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer)
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    uint8_t mode = mouse;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR)
        return os_mbuf_append(ctxt->om, &mode, 1) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, &mode, 1, &size) || size != 1 || mode > static_cast<uint8_t>(MouseMode::Only))
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    mouse = mode;
    mouse_unsaved = true;
    return 0;
}

// Read or write one byte, a UsbMode.
static int usb_mode_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer)
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    uint8_t mode = usb_mode;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR)
        return os_mbuf_append(ctxt->om, &mode, 1) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, &mode, 1, &size) || size != 1 || mode >= static_cast<uint8_t>(UsbMode::Count))
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    usb_mode = mode;
    usb_mode_unsaved = true;
    return 0;
}

// So that settings are open again after a restart. Flash is only written when this changes.
static void keep(bool open)
{
    if (open == static_cast<bool>(kept))
        return;
    kept = open;
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u8(h, "open", kept);
    nvs_commit(h);
    nvs_close(h);
}

// Read: the settings. Write: new settings, or the single byte 0 for the defaults. They are the connected
// controller's, or those of the one chosen through ...0005.
static int access(uint16_t conn, uint16_t, ble_gatt_access_ctxt *ctxt, void *)
{
    if (conn != peer) // only the connection made while the window was open
        return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    const std::lock_guard<std::mutex> guard(profiles_lock);
    uint8_t data[SETTINGS_SIZE];
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        encode(profiles->shown(), data);
        return os_mbuf_append(ctxt->om, data, sizeof data) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    }
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, data, sizeof data, &size))
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    Settings s;
    if (!(size == 1 && data[0] == 0) && !decode(data, size, s))
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    profiles->change(s); // the main loop writes flash, not the Bluetooth task
    return 0;
}

void config_begin(Settings &s)
{
    static Profiles all(s, store);
    profiles = &all;
    profiles->begin();
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "open", &kept);
        uint8_t mode = 0;
        if (nvs_get_u8(h, "mouse", &mode) == ESP_OK && mode <= static_cast<uint8_t>(MouseMode::Only))
            mouse = mode;
        uint8_t type = 0;
        if (nvs_get_u8(h, "usbmode", &type) == ESP_OK && type < static_cast<uint8_t>(UsbMode::Count))
            usb_mode = type;
        nvs_close(h);
    }
}

// Follows which controller is connected, and tells the page when that or the list changes.
static void follow_controller(uint32_t now_ms)
{
    ControllerId id;
    const char *name = "";
    const bool connected = ble_current(id.data(), &name);
    static Owner last;
    const Owner now = connected ? Owner(id) : Owner();
    if (now != last) {
        last = now;
        if (now)
            save_name(id, name);
        controllers_changed = true;
    }
    {
        const std::lock_guard<std::mutex> guard(profiles_lock);
        profiles->connected(now);
        profiles->flush();
    }
    static uint32_t looked_at;
    static int count;
    if (now_ms - looked_at >= 500) {
        looked_at = now_ms;
        PairedController paired[CONFIG_BT_NIMBLE_MAX_BONDS];
        const int n = ble_paired(paired, CONFIG_BT_NIMBLE_MAX_BONDS);
        if (n != count)
            controllers_changed = true;
        count = n;
    }
}

void config_register()
{
    static ble_gatt_chr_def chars[7] = {};
    chars[0].uuid = &VALUE.u;
    chars[0].access_cb = access;
    chars[0].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE;
    chars[1].uuid = &EVENTS.u;
    chars[1].access_cb = events_access;
    chars[1].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY;
    chars[1].val_handle = &events_handle;
    chars[2].uuid = &UPDATE.u;
    chars[2].access_cb = update_access;
    chars[2].flags = BLE_GATT_CHR_F_WRITE;
    chars[3].uuid = &CONTROLLERS.u;
    chars[3].access_cb = controllers_access;
    chars[3].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE;
    chars[4].uuid = &MOUSE.u;
    chars[4].access_cb = mouse_access;
    chars[4].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE;
    chars[5].uuid = &MODE.u;
    chars[5].access_cb = usb_mode_access;
    chars[5].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE;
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
        calm(conn);
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT && event->disconnect.conn.conn_handle == peer) {
        peer = BLE_HS_CONN_HANDLE_NONE;
        listening = debugging = false;
        {
            const std::lock_guard<std::mutex> guard(profiles_lock);
            profiles->choose({});
        }
        if (!finish_wanted) // a whole file is checked and installed even so
            update_abort(), updating = false;
        log_event("settings: page gone");
    } else if (event->type == BLE_GAP_EVENT_SUBSCRIBE && event->subscribe.conn_handle == peer &&
               event->subscribe.attr_handle == events_handle) {
        listening = event->subscribe.cur_notify;
        hello = listening.load();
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
    // No room for a connection just means the page is connecting, and we have not been told yet.
    static int failures;
    if (rc && rc != BLE_HS_ENOMEM && failures++ < 8)
        log_event("settings: could not advertise, %d", rc);
}

// The file is all here: check it, say how it went, and restart into it.
static void install(uint32_t now_ms)
{
    if (finish_wanted && !installed) {
        const char *error = update_finish();
        updating = false;
        if (error) {
            update_error = error;
            if (peer != BLE_HS_CONN_HANDLE_NONE)
                calm(peer);
            finish_wanted = false;
        } else {
            installed = true;
            installed_at = now_ms;
        }
    }
    if (installed && now_ms - installed_at >= 1500)
        esp_restart();
}

// What the last crash left in flash, a line at a time. False after the last one.
static bool crash_text(int n, char (&text)[LineOut::MAX - 8])
{
    static esp_core_dump_summary_t crash;
    static bool found;
    if (n == 0)
        found = esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&crash) == ESP_OK;
    if (!found) {
        std::snprintf(text, sizeof text, "No crash saved.");
        return n == 0;
    }
    if (n == 0) {
        char running[17];
        esp_app_get_elf_sha256(running, sizeof running);
        std::snprintf(text, sizeof text, "Last crash: firmware %.16s (running %s)",
                      reinterpret_cast<const char *>(crash.app_elf_sha256), running);
    } else if (n == 1) {
        char why[120] = "unknown";
        esp_core_dump_get_panic_reason(why, sizeof why);
        std::snprintf(text, sizeof text, "%s", why);
    } else if (n == 2) {
        std::snprintf(text, sizeof text, "task %s, pc 0x%08" PRIx32 ", cause %" PRIu32 ", address 0x%08" PRIx32,
                      crash.exc_task, crash.exc_pc, crash.ex_info.exc_cause, crash.ex_info.exc_vaddr);
    } else if (n == 3) {
        int at = std::snprintf(text, sizeof text, "backtrace");
        for (uint32_t i = 0; i < crash.exc_bt_info.depth && i < 16; i++)
            at += std::snprintf(text + at, sizeof text - at, " 0x%08" PRIx32, crash.exc_bt_info.bt[i]);
    }
    return n < 4;
}

// The next line worth sending, if there is one.
static bool next_line()
{
    char text[LineOut::MAX - 8];
    if (closing) {
        if (told_closing)
            return false;
        told_closing = true;
        out.set('X', closing);
    } else if (hello.exchange(false)) {
        out.set('V', esp_app_get_description()->version);
    } else if (const char *error = update_error.exchange(nullptr)) {
        out.set('E', error);
    } else if (installed) {
        static bool told;
        if (told)
            return false;
        told = true;
        out.set('I', "");
    } else if (was_reset.exchange(false)) {
        out.set('R', "");
    } else if (controllers_changed.exchange(false)) {
        out.set('K', "");
    } else if (!debugging || updating) { // an update has the link to itself
        return false;
    } else if (crash_line >= 0) {
        if (crash_text(crash_line, text))
            out.set('C', text), crash_line++;
        else
            crash_line = -1;
    } else if (status_due) {
        out.set('S', status);
        status_due = false;
    } else {
        char line[LOG_LINE];
        if (!log_read(log_line, line))
            return false;
        out.set('L', line);
    }
    return !out.empty();
}

// Sends a piece at a time, slowly enough that Bluetooth buffers are left for writing to the controller. Nothing
// here may write to the log, which would then never run out.
static void send(uint32_t now_ms)
{
    static uint32_t sent_at;
    if (debug_started.exchange(false))
        log_line = log_oldest(), crash_line = 0;
    const uint16_t conn = peer;
    if (conn == BLE_HS_CONN_HANDLE_NONE || !listening) {
        out.clear();
        was_reset = false;
        return;
    }
    if (now_ms - sent_at < 20 || os_msys_num_free() < 8 || (out.empty() && !next_line()))
        return;
    const uint16_t mtu = ble_att_mtu(conn);
    size_t size;
    const char *piece = out.piece(mtu > 3 ? mtu - 3 : 20, size);
    os_mbuf *om = ble_hs_mbuf_from_flat(piece, size);
    if (om && !ble_gatts_notify_custom(conn, events_handle, om))
        out.taken(size);
    sent_at = now_ms;
}

void config_toggle() { toggle_wanted = true; }

void config_reset()
{
    {
        const std::lock_guard<std::mutex> guard(profiles_lock);
        profiles->reset_all();
    }
    mouse = 0;
    mouse_unsaved = true;
    usb_mode = 0;
    usb_mode_unsaved = true;
    was_reset = true;
    log_event("settings: back to the defaults");
}

MouseMode config_mouse() { return static_cast<MouseMode>(mouse.load()); }

UsbMode config_usb_mode() { return static_cast<UsbMode>(usb_mode.load()); }

bool config_blinking() { return blinking; }

bool config_debugging() { return debugging; }

void config_status(const char *fields)
{
    std::snprintf(status, sizeof status, "%s", fields);
    status_due = true;
}

void config_tick(uint32_t now_ms, bool radio_busy, bool controller_coming, bool controller_blocked)
{
    static bool advertising, started, dropped;
    if (!started) {
        started = true;
        // Not after a crash or a hang: if settings being open caused it, this is the way out.
        const esp_reset_reason_t why_reset = esp_reset_reason();
        const bool crashed = why_reset == ESP_RST_PANIC || why_reset == ESP_RST_INT_WDT ||
                             why_reset == ESP_RST_TASK_WDT || why_reset == ESP_RST_WDT;
        if (kept && !crashed) {
            window.open(now_ms);
            log_event("settings: still open from before the restart");
        } else if (kept) {
            log_event("settings: left closed after a crash");
        }
    }
    const bool was_open = window.is_open();
    const bool connected = peer != BLE_HS_CONN_HANDLE_NONE;
    const char *why = nullptr;
    if (toggle_wanted.exchange(false)) {
        if (was_open && !closing) {
            why = "button";
        } else {
            window.open(now_ms);
            closing = nullptr;
            blinking = true;
            blink_since = now_ms;
            log_event("settings: open");
        }
    }
    if (!why && was_open && !closing && !window.tick(now_ms, connected, debugging || updating))
        why = "time";
    if (why) {
        log_event("settings: closed (%s)", why);
        closing = why;
        told_closing = false;
        closing_at = now_ms;
    }
    // A connected page is told why first, and dropped a moment later.
    if (closing && (!connected || now_ms - closing_at >= 500)) {
        if (connected)
            ble_gap_terminate(peer, BLE_ERR_REM_USER_CONN_TERM);
        window.close();
        closing = nullptr;
    }
    const bool open = window.is_open() && !closing;
    keep(open);
    // An update under way is left to finish.
    if (!connected)
        dropped = false;
    else if (controller_blocked && !updating && !dropped) {
        log_event("settings: making way for the controller");
        dropped = !ble_gap_terminate(peer, BLE_ERR_REM_USER_CONN_TERM);
    }
    blinking = blinking && open && now_ms - blink_since < BLINK_MS;
    if (radio_busy) {
        advertising = false; // the wake signal has taken the advertiser over
    } else if (open && !connected && !controller_coming) {
        if (!advertising || !ble_gap_adv_active())
            advertise(), advertising = true;
    } else if (advertising) {
        ble_gap_adv_stop();
        advertising = false;
    }
    install(now_ms);
    follow_controller(now_ms);
    send(now_ms);
    if (mouse_unsaved.exchange(false))
        save_mouse();
    if (usb_mode_unsaved.exchange(false))
        save_usb_mode();
}
