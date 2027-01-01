#include "usb.hpp"

#include <cstring>

#include "esp_private/usb_phy.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "tusb.h"
#include "device/usbd_pvt.h"

#include "dualsense.hpp"
#include "event_log.hpp"
#include "motion.hpp"
#include "mouse_usb.hpp"
#include "pro2_protocol.hpp"
#include "pro2_report.hpp"
#include "rumble.hpp"
#include "switch1.hpp"
#include "xinput.hpp"

using namespace puckbox;

static pro2::State state;
static sw::State switch1;                          // only the USB task touches this, once running
static ds::Touches touches;                        // the same
static uint8_t mac[6];                             // our address, first byte first
static volatile uint8_t kind, kind_wanted;         // a UsbMode: as on the bus now, and as asked for
static volatile bool rumble_held;                  // under lock: `rumble` stays until changed
static Motion samples[sw::SAMPLES];                // under lock: 5 ms apart, oldest first
static int64_t sampled_at;                         // under lock
static volatile uint8_t mouse_mode, mouse_wanted; // a MouseMode: as on the bus now, and as asked for
static uint8_t buttons_sent;                      // only the USB task touches this
static volatile uint32_t mouse_asked, mouse_moves, mouse_queued, mouse_taken; // for the log
static volatile bool suspended, heard;
static volatile bool sleep_told;
static volatile uint32_t commands, commands_seen, rumbles, reports, controls;
static uint16_t history[48];     // written by the USB task, an entry is complete before `commands` counts it
static volatile uint8_t last_command, last_sub;
static int64_t quiet_until; // input reports wait this long after a reply

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static pro2::Input latest;       // under lock
static MouseMove moved;          // under lock: not sent yet
static MotionEncoder motion;     // under lock
static Rumble rumble;            // under lock
static int64_t rumble_at;        // under lock
static RumbleStats felt;         // under lock
static uint8_t sample_id;        // under lock
static int64_t sample_at;        // under lock
static uint8_t console[6];       // under lock
static bool have_console;        // under lock

void usb_send(const pro2::Input &input)
{
    taskENTER_CRITICAL(&lock);
    latest = input;
    if (input.motion.valid)
        motion.update(input.motion);
    else
        motion.reset();
    const int64_t now = esp_timer_get_time();
    if (now - sampled_at >= 5000) {
        sampled_at = now;
        samples[0] = samples[1];
        samples[1] = samples[2];
        samples[2] = input.motion;
    }
    taskEXIT_CRITICAL(&lock);
}

void usb_mouse(const MouseMove &move)
{
    taskENTER_CRITICAL(&lock);
    moved.buttons = move.buttons;
    moved.dx += move.dx;
    moved.dy += move.dy;
    taskEXIT_CRITICAL(&lock);
    if (move.dx || move.dy || move.buttons)
        mouse_moves = mouse_moves + 1;
}

void usb_set_mouse(MouseMode mode) { mouse_wanted = static_cast<uint8_t>(mode); }

void usb_set_mode(UsbMode mode) { kind_wanted = static_cast<uint8_t>(mode); }

static UsbMode current() { return static_cast<UsbMode>(kind); }
static bool pro() { return current() == UsbMode::Switch2; }
bool usb_can_wake() { return pro(); }

static bool mouse_on() { return mouse_active(current(), static_cast<MouseMode>(mouse_mode)); }
static bool only_mouse() { return pro() && mouse_mode == static_cast<uint8_t>(MouseMode::Only); }

// The mouse is HID instance 0 on its own, and 1 next to the controller.
static uint8_t mouse_instance() { return only_mouse() ? 0 : 1; }

MouseStats usb_mouse_stats()
{
    return {mouse_on() ? mouse_mode : uint8_t{0}, mouse_asked, mouse_moves, mouse_queued, mouse_taken};
}

// Says nothing while nothing changes.
static void pump_mouse()
{
    const uint8_t instance = mouse_instance();
    if (!mouse_on() || !tud_hid_n_ready(instance))
        return;
    const auto step = [](int &left) {
        const int now = left > 127 ? 127 : left < -127 ? -127 : left;
        left -= now;
        return static_cast<int8_t>(now);
    };
    taskENTER_CRITICAL(&lock);
    const uint8_t buttons = moved.buttons;
    const bool news = moved.dx || moved.dy || buttons != buttons_sent;
    const int8_t x = step(moved.dx), y = step(moved.dy);
    taskEXIT_CRITICAL(&lock);
    if (!news)
        return;
    const uint8_t report[mouse::REPORT_SIZE] = {buttons, static_cast<uint8_t>(x), static_cast<uint8_t>(y), 0};
    if (tud_hid_n_report(instance, 0, report, sizeof report))
        mouse_queued = mouse_queued + 1;
    buttons_sent = buttons;
}

Rumble usb_rumble()
{
    taskENTER_CRITICAL(&lock);
    // The console repeats vibration for as long as it should last.
    const int64_t now = esp_timer_get_time();
    Rumble r = rumble_held || now - rumble_at < 200000 ? rumble : Rumble{};
    if (!r.low && !r.high)
        r = sample_rumble(sample_id, (now - sample_at) / 1000);
    taskEXIT_CRITICAL(&lock);
    return r;
}

bool usb_console_address(uint8_t out[6])
{
    taskENTER_CRITICAL(&lock);
    const bool have = have_console;
    memcpy(out, console, 6);
    taskEXIT_CRITICAL(&lock);
    return have;
}

static void load_console()
{
    nvs_handle_t h;
    size_t size = sizeof console;
    if (nvs_open("puckbox", NVS_READONLY, &h) != ESP_OK)
        return;
    have_console = nvs_get_blob(h, "console", console, &size) == ESP_OK && size == sizeof console;
    nvs_close(h);
}

static void save_console(const uint8_t address[6])
{
    taskENTER_CRITICAL(&lock);
    const bool same = have_console && !memcmp(console, address, 6);
    memcpy(console, address, 6);
    have_console = true;
    taskEXIT_CRITICAL(&lock);
    if (same)
        return;
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_blob(h, "console", address, 6);
    nvs_commit(h);
    nvs_close(h);
    log_event("console paired over USB");
}

// ---- replies waiting for their endpoint ----

struct Reply { uint8_t size; uint8_t data[pro2::REPLY_MAX]; };
struct Queue {
    Reply items[4];
    unsigned head = 0, tail = 0;
    void push(const uint8_t *data, unsigned size)
    {
        if (head - tail >= 4)
            return;
        Reply &r = items[head++ % 4];
        r.size = size;
        memcpy(r.data, data, size);
    }
    const Reply *pop() { return tail == head ? nullptr : &items[tail++ % 4]; }
};
static Queue hid_queue, bulk_queue; // only the USB task touches these

// Reports of the other kinds.
static void pump_other()
{
    static int64_t last;
    static uint8_t counter;
    const int64_t now = esp_timer_get_time();
    if (current() != UsbMode::XInput) {
        if (!tud_hid_ready())
            return;
        if (const Reply *r = hid_queue.pop()) {
            tud_hid_report(0, r->data, r->size);
            return;
        }
    }
    // The Switch reads three motion samples each time; the others want the latest state often.
    if (now - last < (current() == UsbMode::Switch1 ? 8000 : 4000))
        return;
    if (current() == UsbMode::Switch1 && !switch1.streaming)
        return;
    if (current() == UsbMode::XInput && (usbd_edpt_busy(0, 0x81) || tud_vendor_write_available() < CFG_TUD_VENDOR_TX_BUFSIZE))
        return;
    taskENTER_CRITICAL(&lock);
    const pro2::Input in = latest;
    Motion recent[sw::SAMPLES];
    memcpy(recent, samples, sizeof recent);
    taskEXIT_CRITICAL(&lock);
    last = now;
    if (current() == UsbMode::Switch1) {
        uint8_t report[sw::REPORT_SIZE];
        sw::build_report(report, static_cast<uint8_t>(now / 5000), in, recent);
        tud_hid_report(0, report, sizeof report);
    } else if (current() == UsbMode::XInput) {
        uint8_t report[xinput::REPORT_SIZE];
        xinput::build_report(report, in);
        tud_vendor_write(report, sizeof report);
        tud_vendor_write_flush();
        reports = reports + 1;
    } else {
        uint8_t report[ds::REPORT_SIZE];
        ds::build_report(report, counter++, in, static_cast<uint32_t>(now * 3), touches);
        tud_hid_report(0x01, report, sizeof report);
    }
}

// Send one thing per endpoint when it is free: a reply first, else an input report.
static void pump()
{
    if (!tud_mounted())
        return;
    pump_mouse();
    if (only_mouse())
        return;
    if (!pro()) {
        pump_other();
        return;
    }
    if (bulk_queue.head != bulk_queue.tail && tud_vendor_write_available() >= pro2::REPLY_MAX) {
        const Reply *r = bulk_queue.pop();
        tud_vendor_write(r->data, r->size);
        tud_vendor_write_flush();
        quiet_until = esp_timer_get_time() + 20000;
    }
    if (!tud_hid_ready())
        return;
    static int64_t last;
    const int64_t now = esp_timer_get_time();
    if (const Reply *r = hid_queue.pop()) {
        tud_hid_report(0, r->data, r->size);
        last = now + 15000; // no input reports right behind a reply
        return;
    }
    if (now - last < 4000 || now < quiet_until)
        return;
    last = now;

    static uint8_t counter, block[pro2::MOTION_SIZE], report[pro2::REPORT_SIZE];
    taskENTER_CRITICAL(&lock);
    const pro2::Input in = latest;
    if (in.motion.valid)
        motion.build(block);
    taskEXIT_CRITICAL(&lock);
    pro2::build_report(report, counter++, in.buttons, in.left, in.right, in.motion.valid ? block : nullptr);
    tud_hid_report(0x09, report, sizeof report);
}

static void count(const uint8_t *request, uint32_t size)
{
    if (commands < 48)
        history[commands] = request[0] << 8 | request[3];
    commands = commands + 1;
    if (request[0] == 0x0A && request[3] == 0x02 && size > 8) { // play a vibration sample
        taskENTER_CRITICAL(&lock);
        sample_id = request[8];
        sample_at = esp_timer_get_time();
        felt.samples++;
        felt.last_sample = sample_id;
        taskEXIT_CRITICAL(&lock);
    }
    commands_seen = commands_seen | 1u << (request[0] & 31);
    last_command = request[0];
    last_sub = request[3];
    // "Shutdown controller", sent to a docked controller when the console goes to sleep:
    // https://github.com/ndeadly/switch2_controller_research/blob/master/commands.md
    if (request[0] == 0x06 && request[3] == 0x02)
        sleep_told = true;
}

// Vibration from a host that is not a Switch 2.
static void take_rumble(const Rumble &r, bool held)
{
    taskENTER_CRITICAL(&lock);
    rumble = r;
    rumble_at = esp_timer_get_time();
    rumble_held = held;
    felt.read++;
    if (r.low > felt.low) felt.low = r.low;
    if (r.high > felt.high) felt.high = r.high;
    if (r.low || r.high)
        felt.last_low = r.low, felt.last_high = r.high;
    taskEXIT_CRITICAL(&lock);
    rumbles = rumbles + 1;
}

// ---- TinyUSB callbacks ----

extern "C" {

const uint8_t *tud_descriptor_device_cb()
{
    switch (current()) {
    case UsbMode::Switch1: return sw::DEVICE;
    case UsbMode::XInput: return xinput::DEVICE;
    case UsbMode::DualSense: return ds::DEVICE;
    default: return only_mouse() ? mouse::DEVICE : pro2::DEVICE;
    }
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t)
{
    static uint8_t both[(sizeof pro2::CONFIG > sizeof sw::CONFIG ? sizeof pro2::CONFIG : sizeof sw::CONFIG) +
                        mouse::ADDED];
    switch (current()) {
    case UsbMode::Switch1: return mouse_on() ? mouse::beside(sw::CONFIG, sizeof sw::CONFIG, both) : sw::CONFIG;
    case UsbMode::XInput: return xinput::CONFIG;
    case UsbMode::DualSense: return ds::CONFIG;
    default: break;
    }
    if (only_mouse())
        return mouse::CONFIG;
    return mouse_on() ? mouse::beside(pro2::CONFIG, sizeof pro2::CONFIG, both) : pro2::CONFIG;
}
const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if (current() == UsbMode::DualSense)
        return ds::HID_REPORT;
    if (!instance && !only_mouse())
        return current() == UsbMode::Switch1 ? sw::HID_REPORT : pro2::HID_REPORT;
    mouse_asked = mouse_asked + 1;
    return mouse::HID_REPORT;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t)
{
    static uint16_t out[32];
    static char serial[15];
    if (index == 0) {
        out[0] = 0x0304;
        out[1] = 0x0409;
        return out;
    }
    if (index > 3 && !pro()) // no extras, such as the one Windows asks for by number
        return nullptr;
    memcpy(serial, state.info + 2, 14);
    const char *maker = only_mouse() ? "PuckBox" : "Nintendo";
    const char *product = only_mouse() ? "PuckBox mouse" : "Switch 2 Pro Controller";
    switch (current()) {
    case UsbMode::Switch1: maker = "Nintendo Co., Ltd.", product = "Pro Controller"; break;
    case UsbMode::XInput: maker = "Microsoft Corporation", product = "Controller"; break;
    case UsbMode::DualSense:
        maker = "Sony Interactive Entertainment", product = "DualSense Wireless Controller";
        break;
    default: break;
    }
    const char *text = index == 1 ? maker : index == 2 ? product : serial;
    unsigned n = 0;
    for (; text[n] && n < 31; n++)
        out[1 + n] = text[n];
    out[0] = 0x0300 | (2 + 2 * n);
    return out;
}

uint16_t tud_hid_get_report_cb(uint8_t, uint8_t id, hid_report_type_t type, uint8_t *out, uint16_t max)
{
    if (current() != UsbMode::DualSense || type != HID_REPORT_TYPE_FEATURE)
        return 0;
    return ds::feature(id, mac, out, max);
}

// Vibration and, for the Switch, the handshake.
static void heard_report(const uint8_t *data, uint16_t len)
{
    Rumble r;
    const bool read = current() == UsbMode::Switch1 ? sw::decode_rumble(data, len, r)
                                                    : ds::decode_rumble(data, len, r);
    if (read)
        take_rumble(r, current() == UsbMode::DualSense);
    if (current() != UsbMode::Switch1)
        return;
    taskENTER_CRITICAL(&lock);
    const pro2::Input in = latest;
    taskEXIT_CRITICAL(&lock);
    uint8_t out[sw::REPORT_SIZE];
    if (sw::answer(switch1, data, len, static_cast<uint8_t>(esp_timer_get_time() / 5000), in, out))
        hid_queue.push(out, sizeof out);
    if (data[0] != 0x10) {
        commands = commands + 1;
        last_command = data[0];
        last_sub = len > 10 && data[0] == 0x01 ? data[10] : data[1];
    }
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t, const uint8_t *data, uint16_t len)
{
    if (instance || only_mouse()) // nothing to tell a mouse
        return;
    if (!len || report_id) // the interrupt OUT endpoint passes id 0 and keeps it in the data
        return;
    if (!pro()) {
        heard_report(data, len);
        return;
    }
    Rumble r;
    const bool read = decode_rumble(data, len, r);
    if (read || data[0] == 0x02) { // 0x02 is the vibration report, understood or not
        taskENTER_CRITICAL(&lock);
        read ? felt.read++ : felt.unread++;
        if (r.low > felt.low) felt.low = r.low;
        if (r.high > felt.high) felt.high = r.high;
        if (r.low || r.high)
            felt.last_low = r.low, felt.last_high = r.high;
        if (!read || r.low || r.high)
            memcpy(felt.sample, data, len < sizeof felt.sample ? len : sizeof felt.sample);
        taskEXIT_CRITICAL(&lock);
    }
    if (read) {
        taskENTER_CRITICAL(&lock);
        rumble = r;
        rumble_at = esp_timer_get_time();
        taskEXIT_CRITICAL(&lock);
        rumbles = rumbles + 1;
        return;
    }
    uint8_t out[pro2::REPLY_MAX];
    if (pro2::answer(state, data, len, out)) {
        count(data, len);
        uint8_t full[64] = {};
        memcpy(full, out, 64);
        hid_queue.push(full, 64);
    }
}

void tud_vendor_rx_cb(uint8_t, const uint8_t *, uint16_t)
{
    uint8_t q[64], out[pro2::REPLY_MAX];
    const uint32_t len = tud_vendor_read(q, sizeof q);
    if (current() == UsbMode::XInput) {
        Rumble r;
        if (xinput::decode_rumble(q, len, r))
            take_rumble(r, true);
        return;
    }
    if (const uint32_t n = len ? pro2::answer(state, q, len, out) : 0) {
        count(q, len);
        bulk_queue.push(out, n);
    }
}

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *request)
{
    static uint8_t reply[64];
    if (stage != CONTROL_STAGE_SETUP)
        return true;
    controls = controls + 1;
    if (!pro())
        return false;
    if (request->bmRequestType == 0xC0 && !request->wValue && !request->wIndex) {
        if (const uint32_t size = pro2::vendor_in(state, request->bRequest, reply))
            return tud_control_xfer(rhport, request, reply, size);
    }
    if (request->bmRequestType == 0x40 && request->bRequest == 0x04 && !request->wLength)
        return tud_control_status(rhport, request);
    return false;
}

void tud_hid_report_complete_cb(uint8_t instance, const uint8_t *, uint16_t)
{
    if (mouse_on() && instance == mouse_instance())
        mouse_taken = mouse_taken + 1;
    else if (!instance && current() != UsbMode::XInput) // input reports of the controller
        reports = reports + 1;
}

void tud_mount_cb()
{
    suspended = false;
    rumble_held = false;
}
void tud_suspend_cb(bool)
{
    suspended = true;
    rumble_held = false; // a PC that stops listening cannot say stop
}
void tud_resume_cb() { suspended = false; }

} // extern "C"

// The console only reads the descriptors when a device is plugged in, so changing them means unplugging, and waiting
// long enough to be noticed but not so long that it counts as the console going to sleep.
static void change_devices()
{
    static int64_t off_since;
    if (mouse_wanted == mouse_mode && kind_wanted == kind && !off_since)
        return;
    // Where the setting changes nothing on the bus, there is no need to plug in again.
    const UsbMode type = current();
    if (!off_since && kind_wanted == kind && !mouse_on() &&
        !mouse_active(type, static_cast<MouseMode>(mouse_wanted))) {
        mouse_mode = mouse_wanted;
        return;
    }
    if (!off_since) {
        tud_disconnect();
        off_since = esp_timer_get_time();
    } else if (esp_timer_get_time() - off_since >= 500000) {
        mouse_mode = mouse_wanted;
        kind = kind_wanted;
        hid_queue = bulk_queue = {};
        switch1.streaming = false;
        sleep_told = false;
        taskENTER_CRITICAL(&lock);
        moved = {};
        rumble = {};
        rumble_held = false;
        sample_id = 0;
        taskEXIT_CRITICAL(&lock);
        buttons_sent = 0;
        mouse_asked = 0;
        mouse_moves = 0;
        mouse_queued = 0;
        mouse_taken = 0;
        tud_connect();
        off_since = 0;
        log_event("usb: controller type %d, mouse mode %d", kind, mouse_mode);
    }
}

static void usb_task(void *)
{
    while (true) {
        tud_task_ext(1, false);
        change_devices();
        if (tud_connected())
            heard = true;
        pump();
        if (state.finalized && state.have_console)
            save_console(state.console);
    }
}

void usb_begin(const uint8_t own_address[6], UsbMode type, MouseMode mode)
{
    kind = static_cast<uint8_t>(type);
    kind_wanted = kind;
    for (int i = 0; i < 6; i++)
        mac[i] = switch1.mac[i] = own_address[5 - i];
    mouse_mode = static_cast<uint8_t>(mode);
    mouse_wanted = static_cast<uint8_t>(mode);
    memcpy(state.own, own_address, 6);
    pro2::name_it(state);
    load_console();

    static usb_phy_handle_t phy;
    usb_phy_config_t cfg = {};
    cfg.controller = USB_PHY_CTRL_OTG;
    cfg.target = USB_PHY_TARGET_INT;
    cfg.otg_mode = USB_OTG_MODE_DEVICE;
    cfg.otg_speed = USB_PHY_SPEED_FULL;
    ESP_ERROR_CHECK(usb_new_phy(&cfg, &phy));
    tusb_rhport_init_t init = {};
    init.role = TUSB_ROLE_DEVICE;
    init.speed = TUSB_SPEED_FULL;
    tusb_init(0, &init);
    xTaskCreatePinnedToCore(usb_task, "usb", 8192, nullptr, 5, nullptr, 1);
}

bool usb_active() { return tud_mounted() && !suspended; }
bool usb_heard() { return heard; }

RumbleStats usb_rumble_stats(bool take_peak)
{
    taskENTER_CRITICAL(&lock);
    const RumbleStats out = felt;
    if (take_peak)
        felt.low = felt.high = 0;
    taskEXIT_CRITICAL(&lock);
    return out;
}

bool usb_sleep_told()
{
    const bool told = sleep_told;
    if (told)
        sleep_told = false;
    return told;
}

UsbStats usb_stats()
{
    return {tud_mounted(), suspended, commands, commands_seen, rumbles, reports, controls, last_command, last_sub};
}

unsigned usb_history(uint16_t *out, unsigned max)
{
    unsigned n = 0;
    for (; n < max && n < 48 && n < commands; n++)
        out[n] = history[n];
    return n;
}
