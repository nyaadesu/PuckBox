// Steam Controller (2026) over Bluetooth LE.
//
// Report layouts, setting numbers and the Bluetooth characteristics are as published in SDL
// (https://github.com/libsdl-org/SDL, zlib license): src/joystick/hidapi/SDL_hidapi_steam_triton.c,
// steam/controller_structs.h, steam/controller_constants.h and src/hidapi/ios/hid.m. This is new code, not SDL's.
// The power-off command is the one SDL names ID_TURN_OFF_CONTROLLER, with the payload "off!" that
// https://github.com/ddeverill/SteamlessController/pull/115 reports working over Bluetooth.
// The tone report's layout is SDL's MsgHapticLfoTone. Which number is which actuator, and that gain -128 stops one,
// is from tests published by https://github.com/trzz1214/RenHDrum/issues/5 and PadForge's documentation.
#pragma once
#include <cmath>
#include <cstring>

#include "controller.hpp"

namespace puckbox {

class SteamController : public ControllerDriver {
public:
    const char *name() const override { return "Steam Controller"; }
    bool can_rumble() const override { return rumble_ != 0; }

    bool matches(const Advert &advert) const override
    {
        // "Steam Ctrl ...": the name it shows while in pairing mode.
        return std::strncmp(advert.name, "Steam", 5) == 0;
    }

    bool attach(Link &link, const Characteristic *chars, size_t count) override
    {
        input45_ = input47_ = feature_ = rumble_ = tone_ = 0;
        for (auto &a : actuators_)
            a = {};
        for (size_t i = 0; i < count; i++) {
            const int id = short_id(chars[i].uuid);
            if (id == 0x7A) input45_ = chars[i].handle; // report 0x45
            if (id == 0x7C) input47_ = chars[i].handle; // report 0x47
            if (id == 0x34) feature_ = chars[i].handle; // feature reports
            if (id == 0xB5) rumble_ = chars[i].handle;  // output report 0x80
            if (id == 0xB8) tone_ = chars[i].handle;    // output report 0x83
        }
        if (!feature_ || (!input45_ && !input47_))
            return false;
        if (input45_) link.subscribe(input45_);
        if (input47_) link.subscribe(input47_);
        settings_due_ = true;
        rumbling_ = false;
        return true;
    }

    bool input(uint16_t handle, const uint8_t *d, size_t size, Gamepad &pad) override
    {
        const bool r47 = handle == input47_;
        if ((handle != input45_ && !r47) || size < 45)
            return false;

        static constexpr struct { uint32_t bit; Button button; } MAP[] = {
            {0x00000001, Button::A},      {0x00000002, Button::B},       {0x00000004, Button::X},
            {0x00000008, Button::Y},      {0x00000010, Button::Capture}, {0x00000020, Button::RStick},
            {0x00000040, Button::Plus},   {0x00000080, Button::R4},      {0x00000100, Button::R5},
            {0x00000200, Button::R},      {0x00000400, Button::Down},    {0x00000800, Button::Right},
            {0x00001000, Button::Left},   {0x00002000, Button::Up},      {0x00004000, Button::Minus},
            {0x00008000, Button::LStick}, {0x00010000, Button::Home},    {0x00020000, Button::L4},
            {0x00040000, Button::L5},     {0x00080000, Button::L},       {0x00800000, Button::ZR},
            {0x08000000, Button::ZL}, // ZL and ZR here are the click at the end of the trigger
        };
        const uint32_t raw = u16(d + 1) | static_cast<uint32_t>(u16(d + 3)) << 16;
        pad.buttons = 0;
        for (const auto &m : MAP)
            if (raw & m.bit)
                pad.press(m.button);
        pad.left_trigger = axis(d + 5);
        pad.right_trigger = axis(d + 7);

        pad.left = {axis(d + 9), axis(d + 11)};
        pad.right = {axis(d + 13), axis(d + 15)};
        const uint8_t *pads = d + (r47 ? 19 : 17);
        pad.left_pad = {(raw & 0x02000000) != 0, axis(pads), axis(pads + 2)};
        pad.right_pad = {(raw & 0x00200000) != 0, axis(pads + 6), axis(pads + 8)};

        // 0x45 has a 32 bit microsecond clock, 0x47 a 16 bit clock counting 32 us.
        const uint8_t *imu = d + (r47 ? 31 : 29);
        if (r47)
            clock47_ += static_cast<uint16_t>(u16(imu) - last47_) * 32u, last47_ = u16(imu);
        pad.motion.time_us = r47 ? clock47_ : u16(imu) | static_cast<uint32_t>(u16(imu + 2)) << 16;
        const uint8_t *samples = imu + (r47 ? 2 : 4);
        bool any = false;
        for (int i = 0; i < 3; i++) {
            pad.motion.accel[i] = s16(samples + 2 * i) / 16384.0f;          // +-2 g
            pad.motion.gyro[i] = s16(samples + 6 + 2 * i) * 2000 / 32768.0f; // +-2000 deg/s
            any |= pad.motion.accel[i] != 0;
        }
        pad.motion.valid = any; // all zero until the IMU has been switched on
        return true;
    }

    void tick(Link &link, uint32_t now_ms, const Rumble &rumble) override
    {
        // With pitches to play, the tones do it and the plain motors rest.
        const bool tones = tone_ && rumble.has_tones();
        const uint16_t low = tones ? 0 : rumble.low, high = tones ? 0 : rumble.high;
        if (tone_)
            play_tones(link, now_ms, tones ? rumble : Rumble{});
        // The controller falls back to mouse and keyboard mode unless told again every few seconds.
        if (settings_due_ || now_ms - settings_at_ >= 3000) {
            // Command 0x87 (set settings): mouse/keyboard mode off (9), raw accelerometer and gyro on (48).
            static constexpr uint8_t SETTINGS[] = {0x87, 6, 9, 0, 0, 48, 0x18, 0};
            link.write(feature_, SETTINGS, sizeof SETTINGS, true);
            settings_due_ = false;
            settings_at_ = now_ms;
        }
        // Rumble stops by itself after about 50 ms, so it is repeated while wanted.
        const bool want = low || high;
        if (rumble_ && (want || rumbling_) && (now_ms - rumble_at_ >= 40 || want != rumbling_)) {
            const uint8_t r[9] = {0, 0, 0, static_cast<uint8_t>(low), static_cast<uint8_t>(low >> 8), 0,
                                  static_cast<uint8_t>(high), static_cast<uint8_t>(high >> 8), 0};
            // With a response, as SDL writes output reports over Bluetooth (src/hidapi/ios/hid.m).
            link.write(rumble_, r, sizeof r, true);
            rumbling_ = want;
            rumble_at_ = now_ms;
        }
    }

    void sleep(Link &link) override
    {
        static constexpr uint8_t OFF[] = {0x9F, 4, 'o', 'f', 'f', '!'};
        link.write(feature_, OFF, sizeof OFF, true);
    }

private:
    // One actuator: what it was last told, and when.
    struct Actuator {
        uint16_t hz = 0;
        int8_t gain = OFF_GAIN;
        uint32_t at = 0;
    };
    static constexpr int8_t OFF_GAIN = -128;
    static constexpr uint32_t WRITE_GAP_MS = 10;  // between any two, so that input keeps the airtime
    static constexpr uint32_t CHANGE_MS = 40;     // between two changes of one actuator
    static constexpr uint32_t REPEAT_MS = 100;    // a held tone is asked for again,
    static constexpr uint16_t TONE_MS = 200;      // and ends by itself if that stops

    static int8_t gain_db(const Tone &t)
    {
        if (t.strength < 656 || !t.hz) // under -40 dB
            return OFF_GAIN;
        return static_cast<int8_t>(std::lround(20.0f * std::log10(t.strength / 65535.0f)));
    }

    // Low pitches go to the grip on that side and high ones to the trackpad, so that both play at once.
    void play_tones(Link &link, uint32_t now, const Rumble &r)
    {
        if (now - tone_at_ < WRITE_GAP_MS)
            return;
        const struct { uint8_t number; const Tone &tone; } want[4] = {
            {3, r.left.low}, {4, r.right.low}, {0, r.left.high}, {1, r.right.high}};
        for (int i = 0; i < 4; i++) {
            const int n = (next_actuator_ + i) % 4;
            Actuator &a = actuators_[n];
            const int8_t gain = gain_db(want[n].tone);
            const uint16_t hz = gain == OFF_GAIN ? 0 : want[n].tone.hz < 30 ? 30 : want[n].tone.hz;
            const bool on = gain != OFF_GAIN, was_on = a.gain != OFF_GAIN;
            const bool changed = hz != a.hz || gain != a.gain;
            const bool due = on ? (changed && (!was_on || now - a.at >= CHANGE_MS)) || now - a.at >= REPEAT_MS : was_on;
            if (!due)
                continue;
            const uint16_t ms = on ? TONE_MS : 0;
            const uint8_t report[9] = {want[n].number, static_cast<uint8_t>(gain), static_cast<uint8_t>(hz),
                                       static_cast<uint8_t>(hz >> 8), static_cast<uint8_t>(ms),
                                       static_cast<uint8_t>(ms >> 8), 0, 0, 0};
            link.write(tone_, report, sizeof report, true);
            a = {hz, gain, now};
            tone_at_ = now;
            next_actuator_ = (n + 1) % 4;
            return;
        }
    }

    // Valve's characteristics are 100F6Cxx-1735-4313-B402-38567131E5F3. Returns xx, or -1.
    static int short_id(const Uuid &u)
    {
        static constexpr uint8_t BASE[12] = {0xF3, 0xE5, 0x31, 0x71, 0x56, 0x38, 0x02, 0xB4, 0x13, 0x43, 0x35, 0x17};
        if (std::memcmp(u, BASE, sizeof BASE) || u[13] != 0x6C || u[14] != 0x0F || u[15] != 0x10)
            return -1;
        return u[12];
    }
    static uint16_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
    static int16_t s16(const uint8_t *p) { return static_cast<int16_t>(u16(p)); }
    static float axis(const uint8_t *p)
    {
        const float v = s16(p) / 32767.0f;
        return v < -1 ? -1 : v;
    }

    uint16_t input45_ = 0, input47_ = 0, feature_ = 0, rumble_ = 0, tone_ = 0, last47_ = 0;
    Actuator actuators_[4];
    uint32_t tone_at_ = 0;
    int next_actuator_ = 0;
    uint32_t settings_at_ = 0, rumble_at_ = 0, clock47_ = 0;
    bool settings_due_ = false, rumbling_ = false;
};

} // namespace puckbox
