// PuckBox: a controller in over Bluetooth, a wired controller out over USB (a Switch 2 Pro Controller unless the
// settings say otherwise). This file only connects the three layers: controllers/, translate/ and console/.

#include <cstdio>

#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "bluetooth.hpp"
#include "button.hpp"
#include "config_service.hpp"
#include "console_power.hpp"
#include "event_log.hpp"
#include "event_stream.hpp"
#include "radio.hpp"
#include "steam_controller.hpp"
#include "translator.hpp"
#include "usb.hpp"
#include "wake.hpp"

using namespace puckbox;

// Supported controllers. A new one is a file in controllers/ and a line here.
static SteamController steam;
static ControllerDriver *const DRIVERS[] = {&steam};

constexpr gpio_num_t BUTTON = GPIO_NUM_0, LED = GPIO_NUM_21; // XIAO ESP32-S3, both active low

static Settings settings; // changed by the settings page
static volatile bool home_down;

static ReportGaps gaps; // for debugging; written by the Bluetooth task, read and reset by the main loop

static void on_pad(const Gamepad &pad)
{
    if (config_debugging())
        gaps.seen(esp_timer_get_time());
    home_down = pad.pressed(Button::Home);
    static TrackpadMouse mouse;
    const MouseMove move = mouse.update(pad, settings.trigger_press);
    if (config_mouse() == MouseMode::Off || config_usb_mode() != UsbMode::Switch2) {
        usb_send(translate(pad, settings));
    } else {
        usb_mouse(move);
        usb_send(translate(TrackpadMouse::rest(pad), settings));
    }
}

static uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// What has to survive the dock cutting the power: "connected" and "told".
static bool load_flag(const char *key)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("puckbox", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, key, &v);
        nvs_close(h);
    }
    return v;
}

static void save_flag(const char *key, bool value)
{
    nvs_handle_t h;
    if (nvs_open("puckbox", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u8(h, key, value);
    nvs_commit(h);
    nvs_close(h);
}

// For telling the dock's restarts apart and seeing what the console does before it cuts the power: USB coming and
// going, how long each start lasted, what the console read and asked for, and requests that arrive later.
static void log_start(uint32_t now, bool connected)
{
    static uint32_t next = 500, seen;
    static int later = 40; // lines, so that a chatty console cannot fill the log
    static bool active, listed;
    const UsbStats usb = usb_stats();
    if (usb_active() != active) {
        active = usb_active();
        log_event("usb %s: mounted %d, suspended %d", active ? "on" : "off", usb.mounted, usb.suspended);
    }
    if (now > 6000 && usb.commands != seen && later) {
        later--;
        log_event("usb request %02x/%02x, %lu so far", usb.last, usb.last_sub, static_cast<unsigned long>(usb.commands));
    }
    seen = usb.commands;
    if (!listed && now >= 5000) {
        listed = true;
        uint16_t history[48];
        const unsigned n = usb_history(history, 48);
        for (unsigned i = 0; i < n; i += 16) {
            char text[16 * 6 + 1];
            for (unsigned j = i, at = 0; j < n && j < i + 16; j++)
                at += snprintf(text + at, sizeof text - at, " %02x.%02x", history[j] >> 8, history[j] & 0xff);
            log_event("usb asked%s", text);
        }
    }
    if (next > 30000 || now < next)
        return;
    next += next < 6000 ? 500 : 1000;
    log_event("up: usb %d%d%d, %lu cmds (seen %lx, last %02x/%02x), %lu reads, %lu ctrl, %lu rumbles, pad %d",
              usb.mounted, usb.suspended, usb_heard(), static_cast<unsigned long>(usb.commands),
              static_cast<unsigned long>(usb.seen), usb.last, usb.last_sub, static_cast<unsigned long>(usb.reports),
              static_cast<unsigned long>(usb.controls), static_cast<unsigned long>(usb.rumbles), connected);
}

// While the wake signal goes out, until the dock cuts the power: how long that took, and what USB did meanwhile.
static void log_wake(uint32_t now, bool waking)
{
    static uint32_t since, next;
    if (!waking) {
        next = 0;
        return;
    }
    if (!next)
        since = now, next = now + 250;
    if (now < next)
        return;
    next += 250;
    const UsbStats usb = usb_stats();
    log_event("waking: %lu ms, usb %d%d%d, %lu cmds, %lu reads", static_cast<unsigned long>(now - since), usb.mounted,
              usb.suspended, usb_heard(), static_cast<unsigned long>(usb.commands),
              static_cast<unsigned long>(usb.reports));
}

// What vibration arrived from the console and whether it could be passed on. Quiet while there is none.
static void log_rumble(uint32_t now)
{
    static uint32_t at, read, unread, asked, failed;
    static int lines = 60, samples = 6; // per start, so that a game cannot fill the log
    if (now - at < 1000)
        return;
    at = now;
    const RumbleStats r = usb_rumble_stats();
    const uint32_t fails = ble_write_failures();
    if ((r.read == read && r.unread == unread && r.samples == asked && fails == failed) || !lines)
        return;
    lines--;
    log_event("rumble: %lu read, %lu not, %lu samples (last %u), strongest %u %u, %lu failed writes, strength %d%%",
              static_cast<unsigned long>(r.read), static_cast<unsigned long>(r.unread),
              static_cast<unsigned long>(r.samples), r.last_sample, r.low, r.high,
              static_cast<unsigned long>(fails), static_cast<int>(settings.rumble_strength * 100 + 0.5f));
    if ((r.low || r.high || r.unread != unread) && samples) {
        samples--;
        char text[sizeof r.sample * 2 + 1];
        for (unsigned i = 0; i < sizeof r.sample; i++)
            snprintf(text + 2 * i, 3, "%02x", r.sample[i]);
        log_event("rumble bytes %s", text);
    }
    read = r.read, unread = r.unread, asked = r.samples, failed = fails;
}

// Whether the host took up the mouse: it has to read its description and then take the reports. Quiet while the
// mouse test is off.
static void log_mouse(uint32_t now)
{
    static uint32_t at;
    static MouseStats last;
    static int lines = 40; // per start, so that moving the pad cannot fill the log
    if (now - at < 2000)
        return;
    at = now;
    const MouseStats m = usb_mouse_stats();
    if (!m.mode || !lines ||
        (m.mode == last.mode && m.asked == last.asked && m.moves == last.moves && m.taken == last.taken))
        return;
    lines--;
    last = m;
    log_event("mouse: mode %d, description read %lu, pad moves %lu, reports %lu queued, %lu taken", m.mode,
              static_cast<unsigned long>(m.asked), static_cast<unsigned long>(m.moves),
              static_cast<unsigned long>(m.queued), static_cast<unsigned long>(m.taken));
}

// Once a second while the page is debugging.
static void report_status(uint32_t now, const ConsolePower &power, bool connected)
{
    static uint32_t at;
    if (!config_debugging()) {
        gaps.reset();
        at = now;
        return;
    }
    if (now - at < 1000)
        return;
    const ReportGaps g = gaps;
    gaps.reset();
    const char *console = power.state() == ConsolePower::State::Awake    ? "awake"
                          : power.state() == ConsolePower::State::Asleep ? "asleep"
                                                                         : "starting";
    char text[400]; // config_status() keeps what fits in one line to the page
    const RumbleStats felt = usb_rumble_stats(false);
    snprintf(text, sizeof text,
             "Console %s%s\tController %s, link %.2f ms\t%lu reports/s, gap %.1f ms average, %.1f ms worst\t"
             "Vibration %lu, %lu unread, %lu samples, last %u %u, %lu write errors\tUp %lu s, %u KB free\t"
             "Firmware %s",
             console, power.waking() && usb_can_wake() ? ", sending wake signal" : "", connected ? "connected" : "not connected",
             ble_interval_ms(), static_cast<unsigned long>(g.count * 1000 / (now - at)),
             g.gaps ? g.total_us / 1000.0f / g.gaps : 0.0f, g.max_us / 1000.0f, static_cast<unsigned long>(felt.read),
             static_cast<unsigned long>(felt.unread), static_cast<unsigned long>(felt.samples), felt.last_low,
             felt.last_high, static_cast<unsigned long>(ble_write_failures()), static_cast<unsigned long>(now / 1000),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             esp_app_get_description()->version);
    config_status(text);
    at = now;
}

// BOOT: one short press opens pairing, three open or close settings, five put the default settings back, and holding it
// for 10 s forgets all controllers.
static void button()
{
    static PressCounter counter;
    switch (counter.update(!gpio_get_level(BUTTON), now_ms())) {
    case 1: ble_open_pairing(); break;
    case 3: config_toggle(); break;
    case 5: config_reset(); break;
    case PressCounter::HELD: ble_forget_controllers(); break;
    }
}

// Light: slowly on and off for two minutes after the button opens settings. Otherwise on while a controller is connected, fast blinking
// while a new one is accepted, and a short blink every 2 s while looking for a paired one. Off while the console
// sleeps with no controller.
static void light(bool connected, bool asleep)
{
    const uint32_t t = now_ms();
    const bool on = config_blinking()  ? t % 1000 < 500
                    : connected        ? true
                    : ble_pairing_open() ? t % 200 < 100
                                         : !asleep && t % 2000 < 60;
    gpio_set_level(LED, !on);
}

extern "C" void app_main()
{
    if (nvs_flash_init() != ESP_OK) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    gpio_config_t in = {};
    in.pin_bit_mask = 1ULL << BUTTON;
    in.mode = GPIO_MODE_INPUT;
    in.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&in);
    gpio_config_t out = {};
    out.pin_bit_mask = 1ULL << LED;
    out.mode = GPIO_MODE_OUTPUT;
    gpio_config(&out);
    gpio_set_level(LED, 1);
    log_init();

    const bool remembered = load_flag("connected"), told = load_flag("told");
    log_event("start: %s, reset %d, controller %s before%s", esp_ota_get_running_partition()->label,
              static_cast<int>(esp_reset_reason()), remembered ? "was connected" : "was not connected",
              told ? ", console was going to sleep" : "");
    ConsolePower power(remembered, now_ms(), told);

    config_begin(settings);
    radio_begin();
    ble_begin(DRIVERS, sizeof DRIVERS / sizeof DRIVERS[0], on_pad);
    uint8_t own[6];
    radio_address(own);
    log_event("usb: controller type %d, mouse mode %d", static_cast<int>(config_usb_mode()),
              static_cast<int>(config_mouse()));
    usb_begin(own, config_usb_mode(), config_mouse());

    bool saved = remembered, saved_told = told, proven = false;
    auto state = ConsolePower::State::Starting;
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr)); // a main loop that hangs restarts the board
    while (true) {
        esp_task_wdt_reset();
        const uint32_t now = now_ms();
        button();
        usb_set_mode(config_usb_mode());
        usb_set_mouse(config_mouse());
        ble_tick(now, translate(usb_rumble(), settings));
        const bool connected = ble_connected();
        log_start(now, connected);
        const bool sleep_told = usb_sleep_told();
        if (sleep_told)
            log_event("the console says it is going to sleep");
        const auto act =
            power.tick(now, usb_active(), usb_heard(), connected, home_down, sleep_told, ble_linked());
        // Saved before acting: the power may be cut at any moment from here.
        if (power.told_to_sleep() != saved_told) {
            saved_told = power.told_to_sleep();
            save_flag("told", saved_told);
        }
        if (power.remember() != saved) {
            saved = power.remember();
            save_flag("connected", saved);
        }
        if (power.state() != state) {
            state = power.state();
            log_event("console %s", state == ConsolePower::State::Awake ? "awake" : "asleep");
        }
        if (act.sleep_controller) {
            log_event("switching the controller off");
            ble_sleep_controller();
        }
        if (act.stop_wake)
            wake_stop();
        if (act.start_wake && usb_can_wake()) {
            uint8_t console[6];
            if (usb_console_address(console))
                wake_start(console);
            else
                log_event("wake: no console paired yet; plug into the dock with the console on");
        }
        log_rumble(now);
        log_mouse(now);
        const bool waking = power.waking() && usb_can_wake(); // nothing is sent for other hosts
        log_wake(now, waking);
        report_status(now, power, connected);
        config_tick(now, waking, ble_coming(), ble_blocked());
        light(connected, state == ConsolePower::State::Asleep);
        // Everything started and has run a while: keep this firmware. Without this, an update is rolled back.
        if (!proven && now >= 10000) {
            esp_ota_mark_app_valid_cancel_rollback();
            proven = true;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
