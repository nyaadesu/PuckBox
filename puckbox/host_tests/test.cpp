#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "button.hpp"
#include "console_power.hpp"
#include "dualsense.hpp"
#include "event_stream.hpp"
#include "log_ring.hpp"
#include "motion.hpp"
#include "profiles.hpp"
#include "mouse.hpp"
#include "mouse_usb.hpp"
#include "pro2_protocol.hpp"
#include "pro2_report.hpp"
#include "rumble.hpp"
#include "settings_window.hpp"
#include "settings_wire.hpp"
#include "switch1.hpp"
#include "steam_controller.hpp"
#include "translator.hpp"
#include "wake_signal.hpp"
#include "xinput.hpp"

using namespace puckbox;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

struct FakeLink : Link {
    struct Write { uint16_t handle; std::vector<uint8_t> data; };
    std::vector<uint16_t> subscribed;
    std::vector<Write> writes;
    void subscribe(uint16_t h) override { subscribed.push_back(h); }
    void write(uint16_t h, const uint8_t *d, size_t n, bool) override { writes.push_back({h, {d, d + n}}); }
};

static Characteristic valve(uint8_t id, uint16_t handle)
{
    Characteristic c = {{0xF3, 0xE5, 0x31, 0x71, 0x56, 0x38, 0x02, 0xB4, 0x13, 0x43, 0x35, 0x17, id, 0x6C, 0x0F, 0x10},
                        handle};
    return c;
}

static void put16(uint8_t *p, int v) { p[0] = v, p[1] = v >> 8; }

static void steam()
{
    SteamController driver;
    FakeLink link;
    CHECK(driver.matches({"Steam Ctrl 1234"}));
    CHECK(!driver.matches({"Xbox Wireless Controller"}));
    CHECK(!driver.matches({""}));
    const Characteristic none[] = {valve(0x33, 3)};
    CHECK(!driver.attach(link, none, 1));
    const Characteristic chars[] = {valve(0x7A, 10), valve(0x7C, 12), valve(0x34, 20), valve(0xB5, 30)};
    CHECK(driver.attach(link, chars, 4));
    CHECK(link.subscribed == (std::vector<uint16_t>{10, 12}));

    driver.tick(link, 1000, Rumble{0, 0});
    CHECK(link.writes.size() == 1 && link.writes[0].handle == 20);
    CHECK(link.writes[0].data == (std::vector<uint8_t>{0x87, 6, 9, 0, 0, 48, 0x18, 0}));
    driver.tick(link, 2000, Rumble{0, 0});
    CHECK(link.writes.size() == 1);
    driver.tick(link, 4000, Rumble{0, 0});
    CHECK(link.writes.size() == 2);

    driver.tick(link, 4100, Rumble{0x1234, 0xABCD});
    CHECK(link.writes.back().handle == 30);
    CHECK(link.writes.back().data == (std::vector<uint8_t>{0, 0, 0, 0x34, 0x12, 0, 0xCD, 0xAB, 0}));
    driver.tick(link, 4110, Rumble{0x1234, 0xABCD});
    CHECK(link.writes.size() == 3);
    driver.tick(link, 4200, Rumble{0, 0}); // one report to stop, then quiet
    driver.tick(link, 4300, Rumble{0, 0});
    CHECK(link.writes.size() == 4 && link.writes.back().data[4] == 0);

    driver.sleep(link);
    CHECK(link.writes.back().data == (std::vector<uint8_t>{0x9F, 4, 'o', 'f', 'f', '!'}));

    // With the tone report there, detail is played as pitches, one actuator at a time.
    const Characteristic hd[] = {valve(0x7A, 10), valve(0x34, 20), valve(0xB5, 30), valve(0xB8, 40)};
    FakeLink tones;
    SteamController player;
    CHECK(player.attach(tones, hd, 4));
    player.tick(tones, 1000, Rumble{}); // settings only
    Rumble felt{65535, 0};
    felt.left.low = {160, 65535};
    felt.right.high = {320, 32768};
    player.tick(tones, 1100, felt);
    player.tick(tones, 1105, felt); // too soon after the last one
    player.tick(tones, 1110, felt);
    CHECK(tones.writes.size() == 3); // the plain motors are left alone
    CHECK(tones.writes[1].handle == 40 && tones.writes[1].data == (std::vector<uint8_t>{3, 0, 160, 0, 200, 0, 0, 0, 0}));
    CHECK(tones.writes[2].data == (std::vector<uint8_t>{1, 0xFA, 0x40, 0x01, 200, 0, 0, 0, 0})); // -6 dB
    player.tick(tones, 1150, felt);
    CHECK(tones.writes.size() == 3); // unchanged
    player.tick(tones, 1210, felt);
    player.tick(tones, 1220, felt);
    CHECK(tones.writes.size() == 5); // held
    player.tick(tones, 1230, Rumble{});
    player.tick(tones, 1240, Rumble{});
    player.tick(tones, 1250, Rumble{});
    CHECK(tones.writes.size() == 7); // both stopped, then quiet
    CHECK(tones.writes.back().data[1] == 0x80 && tones.writes.back().data[4] == 0);

    uint8_t r[45] = {};
    r[1] = 0x01;                 // A
    r[2] = 0x01;                 // R5
    put16(r + 5, 32767);         // left trigger
    put16(r + 9, 32767);         // left stick right
    put16(r + 11, -32768);       // and down
    put16(r + 29, 1000);         // IMU clock
    put16(r + 37, 16384);        // 1 g up
    put16(r + 43, 16384);        // 1000 deg/s about Z
    Gamepad pad;
    CHECK(driver.input(10, r, sizeof r, pad));
    CHECK(pad.pressed(Button::A) && pad.pressed(Button::R5) && !pad.pressed(Button::B));
    CHECK(pad.left_trigger == 1 && pad.left.x == 1 && pad.left.y == -1);
    CHECK(pad.motion.valid && pad.motion.time_us == 1000);
    CHECK(std::fabs(pad.motion.accel[2] - 1) < 1e-4f && std::fabs(pad.motion.gyro[2] - 1000) < 0.1f);
    CHECK(!driver.input(99, r, sizeof r, pad));
    CHECK(!driver.input(10, r, 20, pad));

    uint8_t t[45] = {};
    t[2 + 1] = 0x20;             // right trackpad touched (bit 21)
    put16(t + 25, 16384);        // right pad x in report 0x47
    put16(t + 31, 100);          // 16 bit clock, 32 us units
    CHECK(driver.input(12, t, sizeof t, pad));
    CHECK(pad.right_pad.touched && std::fabs(pad.right_pad.x - 0.5f) < 0.001f);
    CHECK(pad.motion.time_us == 3200 && !pad.motion.valid);
}

static void translation()
{
    Settings s;
    Gamepad pad;
    pad.press(Button::R5);
    pad.press(Button::L4);
    pad.left_trigger = 0.5f;
    pad.right_trigger = 0.1f;
    pad.left = {0.1f, 0.2f};
    pad.left_pad = {true, -0.5f, 0.5f};
    auto out = translate(pad, s);
    CHECK(out.buttons == (pro2::C | pro2::GL | pro2::ZL));
    CHECK(out.left.x == -0.5f && out.left.y == 0.5f);
    s.trackpads_as_sticks = false;
    CHECK(translate(pad, s).left.x == 0.1f);
    s.rumble_strength = 0.5f;
    CHECK(translate(Rumble{1000, 2000}, s).high == 1000);
    s.rumble_strength = 2.5f;
    CHECK(translate(Rumble{1000, 40000}, s).low == 2500 && translate(Rumble{1000, 40000}, s).high == 65535);
}

static void saved_settings()
{
    uint8_t data[SETTINGS_SIZE];
    encode(Settings{}, data);
    CHECK(data[0] == 1 && data[1] == 1 && data[2] == 25 && data[3] == 100 && data[4] == 22);
    CHECK(data[5] == 1 && data[5 + 20] == 0 && data[5 + 21] == 21);

    Settings s;
    data[1] = 0, data[2] = 60, data[3] = 0, data[5 + 20] = 2;
    CHECK(decode(data, sizeof data, s));
    CHECK(!s.trackpads_as_sticks && s.rumble_strength == 0 && s.mapping[20] == Target::B);
    Gamepad pad;
    pad.press(Button::L5);
    pad.press(Button::A);
    CHECK(translate(pad, s).buttons == (pro2::A | pro2::B));

    // Anything wrong leaves the settings as they were.
    for (const int at : {0, 1, 2, 3, 4, 5}) {
        uint8_t bad[SETTINGS_SIZE];
        std::memcpy(bad, data, sizeof bad);
        bad[at] = 251; // one past the strongest vibration, and wrong everywhere else
        CHECK(!decode(bad, sizeof bad, s));
    }
    CHECK(!decode(data, sizeof data - 1, s));
    CHECK(!decode(data, 0, s));
    CHECK(s.mapping[20] == Target::B);

    // Saved with fewer buttons: the rest keep their defaults.
    data[4] = 20;
    CHECK(decode(data, 25, s) && s.mapping[21] == Target::C && s.mapping[20] == Target::None);
}

static void settings_window()
{
    SettingsWindow w;
    CHECK(!w.tick(0, false));
    w.open(1000);
    CHECK(w.tick(121000, false) && w.tick(90000000, true) && w.tick(180000000, false)); // no time limit
    w.close();
    CHECK(!w.tick(180000001, true));
}

static void debugging()
{
    LineOut line;
    CHECK(line.empty());
    line.set('L', "abcdef");
    size_t n;
    const char *p = line.piece(5, n);
    CHECK(n == 5 && !std::memcmp(p, "Labcd", 5));
    p = line.piece(5, n); // not taken yet: the same again
    CHECK(n == 5 && p[0] == 'L');
    line.taken(n);
    p = line.piece(5, n);
    CHECK(n == 3 && !std::memcmp(p, "ef\n", 3));
    line.taken(n);
    CHECK(line.empty());
    const std::string longer(400, 'x');
    line.set('L', longer.c_str());
    p = line.piece(500, n);
    CHECK(n == LineOut::MAX - 1 && p[n - 1] == '\n');

    LogRing ring;
    ring.start(8, 3);
    CHECK(ring.slot(ring.head) == 3);
    uint32_t at = ring.oldest();
    CHECK(ring.slot(at) == 3);
    int n_read = 0;
    while (ring.readable(at))
        at++, n_read++;
    CHECK(n_read == 8 && !ring.readable(at));
    ring.head += 2;
    CHECK(ring.readable(at) && ring.slot(at) == 3);
    ring.head += 20; // written over while nobody read
    CHECK(ring.readable(at) && at == ring.oldest());

    ReportGaps g;
    g.seen(1000000);
    g.seen(1007500);
    g.seen(1023500);
    g.seen(9000000); // a disconnect in between
    CHECK(g.count == 4 && g.gaps == 2 && g.total_us == 23500 && g.max_us == 16000);
}

struct MemoryStore : SettingsStore {
    std::map<Owner, Settings> saved;
    bool load(const Owner &o, Settings &out) override
    {
        if (!saved.count(o))
            return false;
        out = saved[o];
        return true;
    }
    void save(const Owner &o, const Settings &s) override { saved[o] = s; }
    void erase(const ControllerId &id) override { saved.erase(id); }
    void erase_all() override { saved.clear(); }
};

static Settings with_trigger(float t)
{
    Settings s;
    s.trigger_press = t;
    return s;
}

static void profiles()
{
    const ControllerId one{1}, two{2};
    MemoryStore store;
    store.saved[{}] = with_trigger(0.5f); // saved before there were per-controller settings
    Settings live;
    Profiles p(live, store);
    p.begin();
    CHECK(live.trigger_press == 0.5f);
    p.connected(one);
    CHECK(live.trigger_press == 0.5f); // carried over
    p.change(with_trigger(0.6f));
    p.flush();
    CHECK(live.trigger_press == 0.6f && store.saved[one].trigger_press == 0.6f);
    CHECK(store.saved[{}].trigger_press == 0.5f);
    p.choose(two);
    p.change(with_trigger(0.7f));
    p.flush();
    CHECK(live.trigger_press == 0.6f && p.shown().trigger_press == 0.7f); // the other one's does not touch this
    p.connected(two);
    CHECK(live.trigger_press == 0.7f && p.shown().trigger_press == 0.7f);
    p.connected({}); // gone while the page is on it
    CHECK(p.shown().trigger_press == 0.7f && live.trigger_press == 0.5f);
    p.choose(one);
    p.change(with_trigger(0.8f));
    p.connected(one); // connects before the flash was written
    CHECK(live.trigger_press == 0.8f && store.saved[one].trigger_press == 0.8f);
    p.change(with_trigger(0.9f));
    p.forget(one);
    p.flush();
    CHECK(!store.saved.count(one));
    p.reset_all();
    CHECK(store.saved.empty() && live.trigger_press == 0.25f);
}

static void report()
{
    uint8_t out[pro2::REPORT_SIZE], motion[pro2::MOTION_SIZE] = {0xAB};
    pro2::build_report(out, 7, pro2::A | pro2::UP | pro2::C, {0, 0}, {1, -1}, motion);
    CHECK(out[0] == 7 && out[1] == 0x23 && out[2] == 0x02 && out[3] == 0x08 && out[4] == 0x10);
    CHECK((out[5] | (out[6] & 0x0F) << 8) == 1962 && ((out[6] >> 4) | out[7] << 4) == 2082);
    CHECK((out[8] | (out[9] & 0x0F) << 8) == 2126 + 1518 && ((out[9] >> 4) | out[10] << 4) == 2121 - 1600);
    CHECK(out[0x0B] == 0x30 && out[0x0E] == 30 && out[0x0F] == 0xAB);
    pro2::build_report(out, 0, 0, {}, {}, nullptr);
    CHECK(out[0x0E] == 0);
}

static void motion()
{
    MotionEncoder enc;
    Motion m;
    m.valid = true;
    m.accel[2] = 1;
    m.gyro[2] = 90; // a quarter turn in one second
    for (int i = 0; i <= 250; i++) {
        m.time_us = i * 4000;
        enc.update(m);
    }
    const float *q = enc.orientation();
    CHECK(std::fabs(q[2] - 0.7071f) < 0.01f && std::fabs(q[3] - 0.7071f) < 0.01f);
    uint8_t out[30];
    enc.build(out);
    int32_t z;
    std::memcpy(&z, out + 24, 4);
    CHECK(z == 4096 * 68963 && out[3] == 0x0C && out[29] == 0x02);
    CHECK((out[1] >> 4) == 15); // ticks since the last block, capped
    CHECK((out[4] & 3) == 0);   // w still left out
    for (int i = 251; i <= 750; i++) { // on to three quarters: the omitted component changes
        m.time_us = i * 4000;
        enc.update(m);
    }
    enc.build(out);
    CHECK((out[4] & 3) == 3);
    uint8_t again[30];
    enc.build(again);
    CHECK(!std::memcmp(out, again, 30));
}

static void rumble()
{
    uint8_t d[64] = {0x02};
    Rumble r{1, 1};
    CHECK(!decode_rumble(d, sizeof d, r));
    d[1] = 0x50; // left side, one group
    d[3] = 0xFC, d[4] = 0x0F, d[5] = 0xC0, d[6] = 0xFF; // both bands full
    CHECK(decode_rumble(d, sizeof d, r));
    CHECK(r.low == 0xFFFF && r.high == 0xFFFF);
    CHECK(r.left.low.strength == 0xFFFF && r.left.high.strength == 0xFFFF && !r.right.low.strength);
    // The frequencies the console rests at, on the right side.
    uint8_t q[64] = {0x02};
    q[17] = 0x50;
    q[18] = 0x87, q[19] = 0x01 | 0xFC, q[20] = 0x0F | 0x20, q[21] = 0x11 | 0xC0, q[22] = 0xFF;
    CHECK(decode_rumble(q, sizeof q, r));
    CHECK(r.right.high.hz == 168 && r.right.low.hz == 72 && !r.left.low.strength);
    CHECK(!decode_rumble(d, 10, r));
}

static void protocol()
{
    pro2::State s = {};
    const uint8_t own[6] = {1, 2, 3, 4, 5, 6}, console[6] = {9, 8, 7, 6, 5, 4};
    std::memcpy(s.own, own, 6);
    pro2::name_it(s);
    uint8_t out[pro2::REPLY_MAX];
    uint8_t q[16] = {0x03, 0x91, 0, 0x0D, 8, 0, 0, 0, 1, 0};
    std::memcpy(q + 10, console, 6);
    CHECK(pro2::answer(s, q, sizeof q, out) == 12);
    CHECK(s.have_console && !std::memcmp(s.console, console, 6));
    uint8_t ad[31];
    wake_signal(s.console, ad);
    CHECK(ad[3] == 0x1B && ad[12] == 0x69 && ad[13] == 0x20 && !std::memcmp(ad + 17, console, 6) && ad[23] == 0x0F);
}

// Runs the power rules for `ms`, counting what they ask for.
struct Sim {
    ConsolePower power;
    uint32_t now = 0;
    int sleeps = 0, wakes = 0;
    bool usb = false, heard = false, connected = false, home = false, told = false, linked = false;
    explicit Sim(bool remembered, bool was_told = false) : power(remembered, 0, was_told) {}
    void run(uint32_t ms)
    {
        for (const uint32_t end = now + ms; now < end; now += 5) {
            const auto a = power.tick(now, usb, heard, connected, home, told, linked);
            told = false;
            sleeps += a.sleep_controller;
            wakes += a.start_wake;
        }
    }
};

static void samples()
{
    CHECK(sample_rumble(2, 0).high && !sample_rumble(2, 350).high && sample_rumble(2, 500).high);
    CHECK(!sample_rumble(2, 2000).high && !sample_rumble(0, 0).low && !sample_rumble(99, 0).low);
    CHECK(sample_rumble(3, 0).low && !sample_rumble(3, 60).low && sample_rumble(3, 140).low && !sample_rumble(3, 300).low);
}

static void power()
{
    { // the wake does not wait for the controller to be set up, and happens once
        Sim s(false);
        s.run(8000);
        s.linked = true;
        s.run(5);
        CHECK(s.wakes == 1 && !s.sleeps);
        s.run(700);
        s.connected = true;
        s.run(1000);
        CHECK(s.wakes == 1 && !s.sleeps);
    }
    { // linked before the console is known to be asleep: woken once it is
        Sim s(false);
        s.run(1000);
        s.linked = true;
        s.run(400);
        CHECK(!s.wakes);
        s.run(200);
        CHECK(s.wakes == 1);
    }
    { // the controller that was on before the power cut never wakes, even if its setup fails the first time
        for (const bool told : {false, true}) {
            Sim s(true, told);
            s.run(1100);
            s.linked = true;
            s.run(1000);
            s.linked = false;
            s.run(1000);
            s.linked = true;
            s.run(700);
            CHECK(!s.wakes && !s.sleeps);
            s.connected = true;
            s.run(100);
            CHECK(!s.wakes && s.sleeps == 1);
        }
    }
    { // the console says it is going to sleep: off at once, though USB is still up
        Sim s(false);
        s.usb = s.connected = true;
        s.run(10000);
        s.told = true;
        s.run(5);
        CHECK(s.sleeps == 1 && !s.wakes && s.power.told_to_sleep() && s.power.remember());
        s.connected = false;
        s.run(500);
        CHECK(!s.power.remember() && s.sleeps == 1);
    }
    { // the power is cut before the off command got through: off again in the short restart, USB up or not
        Sim s(true, true);
        s.run(300);
        s.usb = true;
        s.run(700);
        s.connected = true;
        s.run(5);
        CHECK(s.sleeps == 1 && !s.wakes && s.power.remember());
        s.told = true;
        s.run(100);
        s.connected = false;
        s.run(3000);
        CHECK(!s.power.remember() && s.sleeps == 1 && !s.wakes);
    }
    { // the same, and it connects only once the console is down
        Sim s(true, true);
        s.run(1100);
        s.connected = true;
        s.run(3000);
        CHECK(s.sleeps >= 1 && !s.wakes && !s.power.told_to_sleep());
    }
    { // switched on by hand in the short restart: left alone, also when told a second time
        Sim s(false, true);
        s.usb = true;
        s.run(2000);
        s.connected = true;
        s.run(2000);
        s.told = true;
        s.run(500);
        CHECK(!s.sleeps && !s.wakes && !s.power.remember());
        Sim next(s.power.remember(), s.power.told_to_sleep()); // the power is cut, it connects again
        next.run(1100);
        next.connected = true;
        next.run(1000);
        CHECK(next.wakes == 1 && !next.sleeps && !next.power.told_to_sleep());
    }
    { // switched on by hand after being told, before the first cut: the same
        Sim s(false);
        s.usb = s.connected = true;
        s.run(10000);
        s.told = true;
        s.run(100);
        s.connected = false;
        s.run(500);
        s.connected = true;
        s.run(2000);
        CHECK(s.sleeps == 1 && !s.wakes && !s.power.remember());
    }
    { // told, but the console stays up: after a while the controller counts as in use again
        Sim s(false);
        s.usb = s.connected = true;
        s.run(10000);
        s.told = true;
        s.run(100);
        s.connected = false;
        s.run(500);
        s.connected = true;
        s.run(ConsolePower::SLEEP_MS);
        CHECK(!s.power.told_to_sleep() && s.power.remember() && s.sleeps == 1);
        s.told = true;
        s.run(100);
        CHECK(s.sleeps == 2 && !s.wakes);
    }
    { // told and then USB goes without a restart: a controller switched on by hand in between wakes
        Sim s(false);
        s.usb = true;
        s.run(10000);
        s.told = true;
        s.run(100);
        s.connected = true;
        s.run(100);
        s.usb = false;
        s.run(3000);
        CHECK(s.wakes == 1 && !s.sleeps);
    }
    { // plugged in with the console on: nothing happens
        Sim s(false);
        s.run(1000);
        s.usb = true;
        s.connected = true;
        s.run(60000);
        CHECK(!s.sleeps && !s.wakes && s.power.remember() && s.power.state() == ConsolePower::State::Awake);
    }
    { // console went to sleep with the controller on: it reconnects and is switched off, then wakes on the next connect
        Sim s(true);
        s.run(1000);
        s.connected = true;
        s.run(400);
        CHECK(!s.sleeps && !s.wakes); // still waiting to see whether USB comes up
        s.run(200);
        CHECK(s.sleeps == 1 && !s.wakes);
        s.connected = false;
        s.run(60000);
        CHECK(!s.power.remember() && s.sleeps == 1);
        s.connected = true;
        s.run(100);
        CHECK(s.wakes == 1 && s.sleeps == 1);
        s.usb = true;
        s.run(100);
        CHECK(!s.power.waking());
    }
    { // console on but slow to set USB up: the controller is left alone
        Sim s(true);
        s.connected = true;
        s.run(1000);
        s.heard = true;
        s.run(3500);
        s.usb = true;
        s.run(1000);
        CHECK(!s.sleeps && !s.wakes);
    }
    { // switched on by hand soon after the console went to sleep, having been off: wakes
        Sim s(false);
        s.run(8000);
        s.connected = true;
        s.run(100);
        CHECK(s.wakes == 1 && !s.sleeps);
    }
    { // it was on, but did not come back by itself: a much later connection wakes
        Sim s(true);
        s.run(120000);
        CHECK(!s.power.remember());
        s.connected = true;
        s.run(100);
        CHECK(s.wakes == 1 && !s.sleeps);
    }
    { // a controller that ignores the off command: asked a few times, never wakes by itself, Home does
        Sim s(true);
        s.connected = true;
        s.run(60000);
        CHECK(s.sleeps == ConsolePower::OFF_TRIES && !s.wakes);
        s.home = true;
        s.run(100);
        CHECK(s.wakes == 1);
    }
    { // USB goes away while the board stays powered
        Sim s(false);
        s.usb = true;
        s.connected = true;
        s.run(10000);
        s.usb = false;
        s.run(1000);
        CHECK(!s.sleeps);
        s.run(2000);
        CHECK(s.sleeps >= 1 && !s.wakes);
        s.connected = false;
        s.run(100000);
        s.connected = true;
        s.run(100);
        CHECK(s.wakes == 1);
    }
    { // expected a controller that never came, console awake: nothing is remembered for next time
        Sim s(true);
        s.usb = true;
        s.run(1000);
        CHECK(!s.power.remember());
    }
    { // the wake signal stops after a while
        Sim s(false);
        s.run(6000);
        s.connected = true;
        s.run(ConsolePower::WAKE_MS + 100);
        CHECK(s.wakes == 1 && !s.power.waking());
    }
}

static void presses()
{
    PressCounter c;
    uint32_t now = 0;
    int last = 0, events = 0;
    const auto run = [&](bool down, uint32_t ms) {
        for (const uint32_t end = now + ms; now < end; now += 5)
            if (const int n = c.update(down, now))
                last = n, events++;
    };
    run(false, 1000);
    run(true, 100), run(false, 1000);
    CHECK(events == 1 && last == 1);
    for (int i = 0; i < 3; i++)
        run(true, 100), run(false, 150);
    run(false, 1000);
    CHECK(events == 2 && last == 3);
    run(true, 2000), run(false, 1000); // neither a press nor long enough
    CHECK(events == 2);
    run(true, 12000);
    CHECK(events == 3 && last == PressCounter::HELD);
    run(false, 1000);
    CHECK(events == 3);
}

static void mouse_test()
{
    TrackpadMouse m;
    Gamepad p;
    p.right_pad = {true, 0.5f, 0.5f};
    MouseMove move = m.update(p, 0.25f);
    CHECK(!move.dx && !move.dy && !move.buttons); // landing is not moving
    p.right_pad = {true, 0.6f, 0.4f};
    move = m.update(p, 0.25f);
    CHECK(move.dx >= 59 && move.dx <= 60 && move.dy >= 59 && move.dy <= 60); // down on the pad is down on screen
    int total = 0;
    for (int i = 1; i <= 100; i++) {
        p.right_pad = {true, 0.6f + i * 0.001f, 0.4f};
        total += m.update(p, 0.25f).dx; // less than a count each time still adds up
    }
    CHECK(total >= 59 && total <= 60);
    p.right_pad = {};
    m.update(p, 0.25f);
    p.right_pad = {true, -0.9f, 0};
    CHECK(!m.update(p, 0.25f).dx);
    p.right_trigger = 1;
    p.press(Button::R);
    p.press(Button::A);
    CHECK(m.update(p, 0.25f).buttons == 3);
    const Gamepad rest = TrackpadMouse::rest(p);
    CHECK(!rest.right_pad.touched && rest.right_trigger == 0 && !rest.pressed(Button::R) && rest.pressed(Button::A));

    CHECK(mouse_active(UsbMode::Switch1, MouseMode::Beside) && !mouse_active(UsbMode::Switch1, MouseMode::Only));
    CHECK(mouse_active(UsbMode::Switch2, MouseMode::Only) && !mouse_active(UsbMode::XInput, MouseMode::Beside));

    // The added interface keeps the lengths in the descriptor right.
    uint8_t two[sizeof pro2::CONFIG + mouse::ADDED], one[sizeof sw::CONFIG + mouse::ADDED];
    for (const uint8_t *config : {mouse::beside(pro2::CONFIG, sizeof pro2::CONFIG, two),
                                  mouse::beside(sw::CONFIG, sizeof sw::CONFIG, one),
                                  static_cast<const uint8_t *>(mouse::CONFIG)}) {
        const unsigned total_size = config[2] | config[3] << 8;
        unsigned at = 0, interfaces = 0;
        while (at < total_size && config[at]) {
            interfaces += config[at + 1] == 4;
            at += config[at];
        }
        CHECK(at == total_size && interfaces == config[4]);
    }
    CHECK(sizeof mouse::CONFIG == 34);
}

static unsigned interfaces_of(const uint8_t *config, unsigned size)
{
    unsigned at = 0, n = 0;
    while (at < size && config[at]) {
        n += config[at + 1] == 4;
        at += config[at];
    }
    CHECK(at == size && size == static_cast<unsigned>(config[2] | config[3] << 8) && n == config[4]);
    return n;
}

static void controller_types()
{
    CHECK(interfaces_of(sw::CONFIG, sizeof sw::CONFIG) == 1);
    CHECK(interfaces_of(ds::CONFIG, sizeof ds::CONFIG) == 1);
    CHECK(interfaces_of(xinput::CONFIG, sizeof xinput::CONFIG) == 1);

    Settings settings;
    Gamepad pad;
    pad.press(Button::A);
    pad.press(Button::Up);
    pad.press(Button::Right);
    pad.press(Button::Home);
    pad.right_trigger = 0.5f;
    pad.left = {1, -1};
    pro2::Input in = translate(pad, settings);
    CHECK(in.zl == 0 && std::fabs(in.zr - 0.5f) < 0.001f);
    CHECK(!in.touch[0].touched);

    uint8_t x[xinput::REPORT_SIZE];
    xinput::build_report(x, in);
    CHECK(x[0] == 0 && x[1] == 20 && x[2] == (0x01 | 0x08) && x[3] == (0x10 | 0x04) && x[4] == 0 && x[5] == 128);
    CHECK(x[6] == 0xFF && x[7] == 0x7F && x[8] == 0x01 && x[9] == 0x80);
    Rumble r;
    const uint8_t x_rumble[8] = {0, 8, 0, 255, 16, 0, 0, 0}, x_lights[3] = {1, 3, 6};
    CHECK(xinput::decode_rumble(x_rumble, 8, r) && r.low == 65535 && r.high == 16 * 257 && !r.has_tones());
    CHECK(!xinput::decode_rumble(x_lights, 3, r));

    // Switch 1
    in.motion.valid = true;
    in.motion.accel[2] = 1;
    in.motion.gyro[0] = 100;
    const Motion samples[3] = {in.motion, in.motion, in.motion};
    uint8_t s[sw::REPORT_SIZE];
    sw::build_report(s, 7, in, samples);
    CHECK(s[0] == 0x30 && s[1] == 7 && s[2] == 0x81);
    CHECK(s[3] == (0x08 | 0x80) && s[4] == (0x10 | 0x80) && s[5] == (0x02 | 0x04));
    CHECK((s[6] | (s[7] & 15) << 8) == 2048 + 1700 && (s[7] >> 4 | s[8] << 4) == 2048 - 1700);
    CHECK((s[17] | s[18] << 8) == 4096); // accel z
    CHECK(static_cast<int16_t>(s[21] | s[22] << 8) == -1429); // roll to the right, about the axis to the left

    sw::State host = {{1, 2, 3, 4, 5, 6}};
    uint8_t out[sw::REPORT_SIZE];
    const uint8_t status[2] = {0x80, 0x01}, start[2] = {0x80, 0x04};
    CHECK(sw::answer(host, status, 2, 0, in, out) && out[0] == 0x81 && out[3] == 3 && out[4] == 6 && out[9] == 1);
    CHECK(!host.streaming && !sw::answer(host, start, 2, 0, in, out) && host.streaming);
    uint8_t read[64] = {0x01, 0, 0, 1, 0x40, 0x40, 0, 1, 0x40, 0x40, 0x10, 0x3D, 0x60, 0, 0, 18};
    CHECK(sw::answer(host, read, sizeof read, 9, in, out));
    CHECK(out[0] == 0x21 && out[1] == 9 && out[13] == 0x90 && out[14] == 0x10 && out[19] == 18 && out[20] == 0xa4);
    read[11] = 0x10, read[12] = 0x80, read[15] = 2; // no user calibration
    CHECK(sw::answer(host, read, sizeof read, 9, in, out) && out[20] == 0xFF && out[21] == 0xFF);
    read[15] = 0x40;
    CHECK(!sw::answer(host, read, sizeof read, 9, in, out));

    const uint8_t quiet[10] = {0x10, 0, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};
    CHECK(sw::decode_rumble(quiet, 10, r) && !r.low && !r.high && r.left.high.hz == 320 && r.left.low.hz == 160);
    const uint8_t full[10] = {0x10, 0, 0x00, 0xC9, 0x40, 0x72, 0x00, 0x01, 0x40, 0x40};
    CHECK(sw::decode_rumble(full, 10, r) && r.left.high.strength == 65535 && r.left.low.strength == 65535);
    CHECK(!r.right.high.strength && r.high == 65535);

    // PS5
    pad.press(Button::Home, false);
    settings.trackpads_as_sticks = false;
    pad.right_pad = {true, 1, -1};
    in = translate(pad, settings);
    ds::Touches touches;
    uint8_t d[ds::REPORT_SIZE];
    ds::build_report(d, 3, in, 0x01020304, touches);
    CHECK(d[0] == 255 && d[1] == 255 && d[5] == 128 && d[6] == 3);
    CHECK(d[7] == (1 | 0x20) && d[8] == 0x08); // up and right, cross, R2
    CHECK(d[27] == 4 && d[30] == 1 && d[32] == 0x80 && d[36] == 0);
    CHECK((d[37] | (d[38] & 15) << 8) == 1919 && (d[38] >> 4 | d[39] << 4) == 1079);
    uint8_t mac[6] = {1, 2, 3, 4, 5, 6}, f[63];
    CHECK(ds::feature(0x05, mac, f, 63) == 40 && ds::feature(0x09, mac, f, 63) == 19 && f[0] == 6);
    CHECK(ds::feature(0x20, mac, f, 63) == 63 && ds::feature(0x77, mac, f, 63) == 0);
    uint8_t p_rumble[48] = {0x02, 0x01, 0, 10, 20};
    CHECK(ds::decode_rumble(p_rumble, 48, r) && r.high == 2570 && r.low == 5140);
    p_rumble[1] = 0;
    CHECK(!ds::decode_rumble(p_rumble, 48, r));
}

int main()
{
    controller_types();
    mouse_test();
    presses();
    steam();
    translation();
    saved_settings();
    settings_window();
    debugging();
    profiles();
    report();
    motion();
    rumble();
    protocol();
    samples();
    power();
    std::printf("%s\n", failures ? "tests failed" : "all tests passed");
    return failures != 0;
}
