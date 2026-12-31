#include "usb.hpp"

#include <cstring>

#include "esp_private/usb_phy.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "tusb.h"

#include "event_log.hpp"
#include "motion.hpp"
#include "mouse_usb.hpp"
#include "pro2_protocol.hpp"
#include "pro2_report.hpp"
#include "rumble.hpp"

using namespace puckbox;

static pro2::State state;
static volatile uint8_t mouse_mode, mouse_wanted; // a MouseMode: as on the bus now, and as asked for
static uint8_t buttons_sent;                      // only the USB task touches this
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
    taskEXIT_CRITICAL(&lock);
}

void usb_mouse(const MouseMove &move)
{
    taskENTER_CRITICAL(&lock);
    moved.buttons = move.buttons;
    moved.dx += move.dx;
    moved.dy += move.dy;
    taskEXIT_CRITICAL(&lock);
}

void usb_set_mouse(MouseMode mode) { mouse_wanted = static_cast<uint8_t>(mode); }

static bool only_mouse() { return mouse_mode == static_cast<uint8_t>(MouseMode::Only); }

// The mouse is HID instance 0 on its own, and 1 next to the controller. Says nothing while nothing changes.
static void pump_mouse()
{
    const uint8_t instance = only_mouse() ? 0 : 1;
    if (mouse_mode == static_cast<uint8_t>(MouseMode::Off) || !tud_hid_n_ready(instance))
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
    tud_hid_n_report(instance, 0, report, sizeof report);
    buttons_sent = buttons;
}

Rumble usb_rumble()
{
    taskENTER_CRITICAL(&lock);
    // The console repeats vibration for as long as it should last.
    const int64_t now = esp_timer_get_time();
    Rumble r = now - rumble_at < 200000 ? rumble : Rumble{};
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

// Send one thing per endpoint when it is free: a reply first, else an input report.
static void pump()
{
    if (!tud_mounted())
        return;
    pump_mouse();
    if (only_mouse())
        return;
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

// ---- TinyUSB callbacks ----

extern "C" {

const uint8_t *tud_descriptor_device_cb() { return only_mouse() ? mouse::DEVICE : pro2::DEVICE; }
const uint8_t *tud_descriptor_configuration_cb(uint8_t)
{
    if (only_mouse())
        return mouse::CONFIG;
    return mouse_mode == static_cast<uint8_t>(MouseMode::Beside) ? mouse::beside() : pro2::CONFIG;
}
const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    return instance || only_mouse() ? mouse::HID_REPORT : pro2::HID_REPORT;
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
    memcpy(serial, state.info + 2, 14);
    const char *text = index == 1   ? only_mouse() ? "PuckBox" : "Nintendo"
                       : index == 2 ? only_mouse() ? "PuckBox mouse" : "Switch 2 Pro Controller"
                                    : serial;
    unsigned n = 0;
    for (; text[n] && n < 31; n++)
        out[1 + n] = text[n];
    out[0] = 0x0300 | (2 + 2 * n);
    return out;
}

uint16_t tud_hid_get_report_cb(uint8_t, uint8_t, hid_report_type_t, uint8_t *, uint16_t) { return 0; }

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t, const uint8_t *data, uint16_t len)
{
    if (instance || only_mouse()) // nothing to tell a mouse
        return;
    if (!len || report_id) // the interrupt OUT endpoint passes id 0 and keeps it in the data
        return;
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
    if (!instance && !only_mouse()) // input reports of the controller
        reports = reports + 1;
}

void tud_mount_cb() { suspended = false; }
void tud_suspend_cb(bool) { suspended = true; }
void tud_resume_cb() { suspended = false; }

} // extern "C"

// The console only reads the descriptors when a device is plugged in, so changing them means unplugging, and waiting
// long enough to be noticed but not so long that it counts as the console going to sleep.
static void change_devices()
{
    static int64_t off_since;
    if (mouse_wanted == mouse_mode && !off_since)
        return;
    if (!off_since) {
        tud_disconnect();
        off_since = esp_timer_get_time();
    } else if (esp_timer_get_time() - off_since >= 500000) {
        mouse_mode = mouse_wanted;
        hid_queue = bulk_queue = {};
        taskENTER_CRITICAL(&lock);
        moved = {};
        taskEXIT_CRITICAL(&lock);
        buttons_sent = 0;
        tud_connect();
        off_since = 0;
        log_event("usb: mouse mode %d", mouse_mode);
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

void usb_begin(const uint8_t own_address[6], MouseMode mode)
{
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
