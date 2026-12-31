#include "bluetooth.hpp"

#include <cstring>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"

#include "event_log.hpp"

using namespace puckbox;

static constexpr uint16_t NONE = BLE_HS_CONN_HANDLE_NONE;
static constexpr uint16_t FAST_INTERVAL = 6; // 7.5 ms, in 1.25 ms units
static constexpr int MAX_CHARS = 64, MAX_CCCDS = MAX_CHARS;

static ControllerDriver *const *drivers;
static int driver_count;
static void (*on_pad)(const Gamepad &);

static SemaphoreHandle_t lock; // guards the driver and the connection state below
static uint16_t conn = NONE;
static ControllerDriver *driver; // the one that claimed this connection, once ready
static ControllerDriver *wanted; // the one that matched the advert
static volatile bool connecting, linked;
// When the radio last refused to connect to a controller, and how long to leave it before trying again. The
// radio refuses while a settings page holds a connection.
static volatile int64_t refused_at;
static int64_t retry_at, retry_after;
static constexpr int64_t FIRST_RETRY_US = 200000, LAST_RETRY_US = 2000000, REFUSED_FOR_US = 3000000;
static int64_t pairing_until, connected_at;
static Gamepad pad;

static Characteristic chars[MAX_CHARS];
static int char_count;
static struct { uint16_t chr, cccd; } cccds[MAX_CCCDS];
static int cccd_count, chr_scan;
static uint16_t to_subscribe[8];
static int subscribe_count, subscribe_next;

static void start_scan();
static int gap_event(ble_gap_event *event, void *);

// ---- the link handed to drivers ----

static uint32_t failures; // only counted up, by the main loop

// The controller's answer to a write: says if it refuses one.
static int written(uint16_t, const ble_gatt_error *error, ble_gatt_attr *attr, void *)
{
    static int refused;
    if (error->status && error->status != BLE_HS_ENOTCONN && refused++ < 8)
        log_event("ble: controller refused a write to %u, %d", attr ? attr->handle : error->att_handle, error->status);
    return 0;
}

class GattLink : public Link {
    void subscribe(uint16_t handle) override
    {
        if (subscribe_count < 8)
            to_subscribe[subscribe_count++] = handle;
    }
    void write(uint16_t handle, const uint8_t *data, size_t size, bool want_response) override
    {
        if (conn == NONE)
            return;
        const int rc = want_response ? ble_gattc_write_flat(conn, handle, data, size, written, nullptr)
                                     : ble_gattc_write_no_rsp_flat(conn, handle, data, size);
        if (rc && failures++ < 8)
            log_event("ble: write failed, %d", rc);
    }
};
static GattLink link;
uint32_t ble_write_failures() { return failures; }

static void drop(const char *why)
{
    log_event("ble: dropping the controller: %s", why);
    if (conn != NONE)
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
}

// ---- setting a new connection up: services, descriptors, subscriptions ----

// One subscription at a time: each write waits for the last to be answered.
static bool first_report;

static int subscribed(uint16_t handle, const ble_gatt_error *error, ble_gatt_attr *, void *)
{
    if (handle != conn)
        return 0;
    if (error && error->status)
        log_event("ble: subscribing failed, %d", error->status);
    while (subscribe_next < subscribe_count) {
        const uint16_t chr = to_subscribe[subscribe_next++];
        for (int i = 0; i < cccd_count; i++) {
            if (cccds[i].chr != chr)
                continue;
            static const uint8_t NOTIFY[2] = {1, 0};
            const int rc = ble_gattc_write_flat(conn, cccds[i].cccd, NOTIFY, 2, subscribed, nullptr);
            log_event("ble: subscribing to handle %u: %d", chr, rc);
            if (!rc)
                return 0;
        }
    }
    return 0;
}

static void attach_driver()
{
    log_event("ble: %d characteristics, %d with notifications", char_count, cccd_count);
    xSemaphoreTake(lock, portMAX_DELAY);
    subscribe_count = subscribe_next = 0;
    first_report = false;
    // The driver that matched the advert goes first; a bonded controller may reconnect without a name.
    for (int i = -1; i < driver_count && !driver; i++) {
        ControllerDriver *d = i < 0 ? wanted : drivers[i];
        if (d && d->attach(link, chars, char_count))
            driver = d;
    }
    const ControllerDriver *found = driver;
    if (found) {
        connected_at = esp_timer_get_time();
        pairing_until = 0;
    }
    xSemaphoreGive(lock);
    if (!found) {
        drop("no driver knows it");
        return;
    }
    log_event("ble: %s connected, vibration %s", found->name(),
              found->can_rumble() ? "found" : "characteristic NOT found");
    static const ble_gatt_error OK = {};
    subscribed(conn, &OK, nullptr, nullptr);
}

static void next_descriptors();

static int descriptor_found(uint16_t handle, const ble_gatt_error *error, uint16_t chr, const ble_gatt_dsc *dsc, void *)
{
    if (handle != conn)
        return 0;
    if (error->status == 0) {
        if (ble_uuid_u16(&dsc->uuid.u) == 0x2902 && cccd_count < MAX_CCCDS)
            cccds[cccd_count++] = {chr, dsc->handle};
        return 0;
    }
    next_descriptors();
    return 0;
}

// Ask each characteristic in turn for its descriptors. A characteristic's end at the next one's declaration.
static void next_descriptors()
{
    while (chr_scan < char_count) {
        const int i = chr_scan++;
        const uint16_t start = chars[i].handle;
        const uint16_t end = i + 1 < char_count ? chars[i + 1].handle - 2 : 0xFFFF;
        if (end > start && !ble_gattc_disc_all_dscs(conn, start, end, descriptor_found, nullptr))
            return;
    }
    attach_driver();
}

static int characteristic_found(uint16_t handle, const ble_gatt_error *error, const ble_gatt_chr *chr, void *)
{
    if (handle != conn)
        return 0;
    if (error->status == 0) {
        if (char_count < MAX_CHARS) {
            Characteristic &c = chars[char_count++];
            // Short UUIDs are given in their full 128 bit form, so drivers see one kind.
            static constexpr uint8_t BASE[16] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10};
            memcpy(c.uuid, BASE, 16);
            if (chr->uuid.u.type == BLE_UUID_TYPE_128) {
                memcpy(c.uuid, chr->uuid.u128.value, 16);
            } else {
                const uint16_t id = ble_uuid_u16(&chr->uuid.u);
                c.uuid[12] = id;
                c.uuid[13] = id >> 8;
            }
            c.handle = chr->val_handle;
        }
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {
        drop("discovery failed");
        return 0;
    }
    // Then find where to write to turn notifications on.
    chr_scan = 0;
    next_descriptors();
    return 0;
}

static int mtu_exchanged(uint16_t handle, const ble_gatt_error *error, uint16_t mtu, void *)
{
    if (handle != conn)
        return 0;
    log_event("ble: MTU %u (%d), looking up characteristics", mtu, error->status);
    char_count = cccd_count = 0;
    if (ble_gattc_disc_all_chrs(conn, 1, 0xFFFF, characteristic_found, nullptr))
        drop("discovery did not start");
    return 0;
}

// ---- scanning and the connection itself ----

static bool bonded(const ble_addr_t &address)
{
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS);
    for (int i = 0; i < n; i++)
        if (!memcmp(peers[i].val, address.val, 6))
            return true;
    return false;
}

static int bond_count()
{
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS);
    return n;
}

bool ble_pairing_open() { return !bond_count() || esp_timer_get_time() < pairing_until; }

// While pairing, says once per start what each named or serviced device nearby advertises, so a controller that
// is not taken can be found in the log.
static void log_advert(const ble_gap_disc_desc &disc, const char *name, int services, bool match)
{
    static struct { uint8_t address[6]; uint8_t type; } seen[24];
    static int count;
    if (!(match || ble_pairing_open()) || count >= 24 || (!*name && !services && disc.event_type != BLE_HCI_ADV_RPT_EVTYPE_DIR_IND))
        return;
    for (int i = 0; i < count; i++)
        if (seen[i].type == disc.event_type && !memcmp(seen[i].address, disc.addr.val, 6))
            return;
    memcpy(seen[count].address, disc.addr.val, 6);
    seen[count++].type = disc.event_type;
    const uint8_t *a = disc.addr.val;
    log_event("ble: saw %02x%02x%02x%02x%02x%02x type %d '%s' services %d%s", a[5], a[4], a[3], a[2], a[1], a[0],
              disc.event_type, name, services, match ? " MATCH" : "");
}

static void advert_seen(const ble_gap_disc_desc &disc)
{
    if (connecting || conn != NONE)
        return;
    ble_hs_adv_fields fields = {};
    char name[32] = "";
    int service_count = 0;
    if (!ble_hs_adv_parse_fields(&fields, disc.data, disc.length_data)) {
        if (fields.name)
            memcpy(name, fields.name, fields.name_len < 31 ? fields.name_len : 31);
        service_count = fields.num_uuids128;
    }

    ControllerDriver *match = nullptr;
    for (int i = 0; i < driver_count && !match; i++)
        if (drivers[i]->matches({name}))
            match = drivers[i];
    log_advert(disc, name, service_count, match != nullptr);
    // A paired controller is taken whatever it says. A new one needs pairing to be open.
    const bool known = bonded(disc.addr);
    if (!known && !(match && ble_pairing_open()))
        return;
    // The name may come in the scan response, so that counts as well as the connectable advertisements.
    if (disc.event_type != BLE_HCI_ADV_RPT_EVTYPE_ADV_IND && disc.event_type != BLE_HCI_ADV_RPT_EVTYPE_DIR_IND &&
        disc.event_type != BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP)
        return;
    const int64_t now = esp_timer_get_time();
    if (refused_at)
        refused_at = now; // it is still there, waiting for its turn
    if (now < retry_at)
        return;

    connecting = true; // before the cancel, so that nothing restarts the scan in between
    ble_gap_disc_cancel();
    ble_gap_conn_params params = {};
    params.scan_itvl = 16;
    params.scan_window = 16;
    params.itvl_min = params.itvl_max = FAST_INTERVAL;
    params.latency = 0;
    params.supervision_timeout = 200; // 2 s
    wanted = match;
    const int rc = ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &disc.addr, 5000, &params, gap_event, nullptr);
    if (!rc || !refused_at) // once per refusal, not at every retry
        log_event("ble: connecting to a %s controller (advert type %d): %d", known ? "paired" : "new",
                  disc.event_type, rc);
    connecting = !rc;
    if (rc) {
        refused_at = now;
        retry_after = !retry_after ? FIRST_RETRY_US : retry_after * 2 < LAST_RETRY_US ? retry_after * 2 : LAST_RETRY_US;
        retry_at = now + retry_after;
        start_scan();
    } else {
        refused_at = retry_at = retry_after = 0;
    }
}

static void start_scan()
{
    if (connecting || conn != NONE || ble_gap_disc_active())
        return;
    ble_gap_disc_params params = {};
    params.itvl = 160;  // 100 ms
    params.window = 128; // 80 ms
    params.passive = 0; // the name may only be in the scan response
    ble_gap_disc(BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &params, gap_event, nullptr);
}

static int gap_event(ble_gap_event *event, void *)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        advert_seen(event->disc);
        break;
    case BLE_GAP_EVENT_CONNECT:
        connecting = false;
        log_event("ble: connect result %d", event->connect.status);
        if (event->connect.status) {
            start_scan();
            break;
        }
        conn = event->connect.conn_handle;
        if (ble_gap_security_initiate(conn))
            drop("could not start encryption");
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.conn_handle != conn)
            break;
        log_event("ble: encryption result %d", event->enc_change.status);
        if (event->enc_change.status) {
            // The controller no longer has our key (paired elsewhere since): forget it, so it can pair again.
            ble_gap_conn_desc desc;
            if (event->enc_change.status == BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING) && !ble_gap_conn_find(conn, &desc))
                ble_store_util_delete_peer(&desc.peer_id_addr);
            drop("encryption failed");
        } else {
            linked = true; // encrypted: it is a controller of ours
            if (ble_gattc_exchange_mtu(conn, mtu_exchanged, nullptr))
                drop("MTU exchange did not start");
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        ble_gap_conn_desc desc;
        if (!ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc))
            ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:
        // The controller asks for other timing this way a few seconds after connecting. There is nothing to edit
        // here (self_params is null): accept it, and ble_tick asks for 7.5 ms again.
        log_event("ble: controller asked for interval %u to %u", event->conn_update_req.peer_params->itvl_min,
                  event->conn_update_req.peer_params->itvl_max);
        return 0;
    case BLE_GAP_EVENT_CONN_UPDATE_REQ:
        // The same request made at the link layer. Keep 7.5 ms.
        event->conn_update_req.self_params->itvl_min = FAST_INTERVAL;
        event->conn_update_req.self_params->itvl_max = FAST_INTERVAL;
        event->conn_update_req.self_params->latency = 0;
        break;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (event->notify_rx.conn_handle != conn)
            break;
        uint8_t data[64];
        uint16_t size = 0;
        if (ble_hs_mbuf_to_flat(event->notify_rx.om, data, sizeof data, &size))
            break;
        xSemaphoreTake(lock, portMAX_DELAY);
        const bool changed = driver && driver->input(event->notify_rx.attr_handle, data, size, pad);
        const Gamepad copy = pad;
        xSemaphoreGive(lock);
        if (changed) {
            if (!first_report)
                log_event("ble: first input report");
            first_report = true;
            on_pad(copy);
        }
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        // The wake signal is connectable; a connection to it ending is not the controller's.
        if (event->disconnect.conn.conn_handle != conn)
            break;
        log_event("ble: controller gone, reason %d", event->disconnect.reason);
        xSemaphoreTake(lock, portMAX_DELAY);
        conn = NONE;
        driver = nullptr;
        linked = false;
        pad = Gamepad{};
        xSemaphoreGive(lock);
        on_pad(Gamepad{});
        start_scan();
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        start_scan();
        break;
    default:
        break;
    }
    return 0;
}

void ble_begin(ControllerDriver *const *list, int count, void (*callback)(const Gamepad &))
{
    drivers = list;
    driver_count = count;
    on_pad = callback;
    lock = xSemaphoreCreateMutex();
}

// An unpairing that was asked for. The connected controller is told to switch off first and given a moment to.
static ble_addr_t unpair_address;
static volatile bool unpair_wanted; // set by the Bluetooth task, cleared by the main loop
static int64_t unpair_at;

static void unpair_tick()
{
    if (!unpair_wanted)
        return;
    const int64_t now = esp_timer_get_time();
    ble_gap_conn_desc desc;
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool connected_to_it = conn != NONE && !ble_gap_conn_find(conn, &desc) &&
                                 !memcmp(desc.peer_id_addr.val, unpair_address.val, 6);
    if (connected_to_it && !unpair_at) {
        if (driver)
            driver->sleep(link);
        unpair_at = now + 300000;
    }
    xSemaphoreGive(lock);
    if (connected_to_it && now < unpair_at)
        return;
    if (connected_to_it)
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    ble_store_util_delete_peer(&unpair_address);
    log_event("ble: controller unpaired");
    unpair_at = 0;
    unpair_wanted = false;
}

void ble_tick(uint32_t now_ms, Rumble rumble)
{
    unpair_tick();
    static int64_t next_update;
    static int updates;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (driver) {
        driver->tick(link, now_ms, rumble);
        // The link sometimes settles at 11.25 ms: ask again a few times.
        ble_gap_conn_desc desc;
        const int64_t now = esp_timer_get_time();
        if (now - connected_at < 2000000)
            updates = 0, next_update = connected_at + 2000000;
        else if (now >= next_update && updates < 5 && !ble_gap_conn_find(conn, &desc) &&
                 desc.conn_itvl != FAST_INTERVAL) {
            ble_gap_upd_params p = {};
            p.itvl_min = p.itvl_max = FAST_INTERVAL;
            p.supervision_timeout = 200;
            ble_gap_update_params(conn, &p);
            updates++;
            next_update = now + 2000000;
        }
    }
    xSemaphoreGive(lock);
    start_scan(); // in case a scan could not be restarted earlier
}

// These are read without the lock: single flags and times, and a stale value is put right on the next look.
bool ble_linked() { return linked; }

bool ble_blocked() { return refused_at && conn == NONE && esp_timer_get_time() - refused_at < REFUSED_FOR_US; }

bool ble_coming() { return ble_blocked() || connecting || (conn != NONE && !driver); }

bool ble_connected()
{
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool yes = driver != nullptr;
    xSemaphoreGive(lock);
    return yes;
}

void ble_open_pairing()
{
    pairing_until = esp_timer_get_time() + 120000000;
    log_event("ble: pairing open for 2 minutes");
}

void ble_forget_controllers()
{
    if (conn != NONE)
        drop("forgetting");
    ble_store_clear();
    log_event("ble: controller pairings erased");
}

int ble_paired(PairedController *out, int max)
{
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS);
    uint8_t current[6];
    const char *name;
    const bool connected = ble_current(current, &name);
    int filled = 0;
    for (int i = 0; i < n && filled < max; i++, filled++) {
        memcpy(out[filled].id, peers[i].val, 6);
        out[filled].connected = connected && !memcmp(peers[i].val, current, 6);
    }
    return filled;
}

bool ble_current(uint8_t id[6], const char **name)
{
    ble_gap_conn_desc desc;
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool yes = driver && !ble_gap_conn_find(conn, &desc);
    if (yes) {
        memcpy(id, desc.peer_id_addr.val, 6);
        *name = driver->name();
    }
    xSemaphoreGive(lock);
    return yes;
}

void ble_unpair(const uint8_t id[6])
{
    if (unpair_wanted)
        return;
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS);
    for (int i = 0; i < n; i++)
        if (!memcmp(peers[i].val, id, 6)) {
            unpair_address = peers[i];
            unpair_wanted = true;
        }
}

void ble_sleep_controller()
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (driver)
        driver->sleep(link);
    xSemaphoreGive(lock);
}


float ble_interval_ms()
{
    ble_gap_conn_desc desc;
    xSemaphoreTake(lock, portMAX_DELAY);
    const float ms = driver && !ble_gap_conn_find(conn, &desc) ? desc.conn_itvl * 1.25f : 0;
    xSemaphoreGive(lock);
    return ms;
}
