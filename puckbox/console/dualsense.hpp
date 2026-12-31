// A wired PS5 controller (054C:0CE6) as a PC sees it: the controls, motion, touchpad and the two vibration motors.
// There is no audio, so no haptics that are sent as sound, and nothing a PS5 console would take for genuine.
//
// The report descriptor and the firmware report come from DS5Dongle (https://github.com/awalol/DS5Dongle, MIT license,
// see NOTICES.md). The report layouts are those the Linux driver hid-playstation and SDL read.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gamepad.hpp"
#include "pro2_input.hpp"

namespace puckbox::ds {

static const uint8_t DEVICE[18] = {18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x4C, 0x05, 0xE6, 0x0C, 0x00, 0x01, 1, 2, 0, 1};
static const uint8_t HID_REPORT[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,
    0x09, 0x33, 0x09, 0x34, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x06, 0x81, 0x02, 0x06,
    0x00, 0xff, 0x09, 0x20, 0x95, 0x01, 0x81, 0x02, 0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07,
    0x35, 0x00, 0x46, 0x3b, 0x01, 0x65, 0x14, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x65, 0x00, 0x05,
    0x09, 0x19, 0x01, 0x29, 0x0f, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x06,
    0x00, 0xff, 0x09, 0x21, 0x95, 0x0d, 0x81, 0x02, 0x06, 0x00, 0xff, 0x09, 0x22, 0x15, 0x00, 0x26,
    0xff, 0x00, 0x75, 0x08, 0x95, 0x34, 0x81, 0x02, 0x85, 0x02, 0x09, 0x23, 0x95, 0x2f, 0x91, 0x02,
    0x85, 0x05, 0x09, 0x33, 0x95, 0x28, 0xb1, 0x02, 0x85, 0x08, 0x09, 0x34, 0x95, 0x2f, 0xb1, 0x02,
    0x85, 0x09, 0x09, 0x24, 0x95, 0x13, 0xb1, 0x02, 0x85, 0x0a, 0x09, 0x25, 0x95, 0x1a, 0xb1, 0x02,
    0x85, 0x0b, 0x09, 0x41, 0x95, 0x29, 0xb1, 0x02, 0x85, 0x0c, 0x09, 0x42, 0x95, 0x29, 0xb1, 0x02,
    0x85, 0x20, 0x09, 0x26, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0x21, 0x09, 0x27, 0x95, 0x04, 0xb1, 0x02,
    0x85, 0x22, 0x09, 0x40, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0x80, 0x09, 0x28, 0x95, 0x3f, 0xb1, 0x02,
    0x85, 0x81, 0x09, 0x29, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0x82, 0x09, 0x2a, 0x95, 0x09, 0xb1, 0x02,
    0x85, 0x83, 0x09, 0x2b, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0x84, 0x09, 0x2c, 0x95, 0x3f, 0xb1, 0x02,
    0x85, 0x85, 0x09, 0x2d, 0x95, 0x02, 0xb1, 0x02, 0x85, 0xa0, 0x09, 0x2e, 0x95, 0x01, 0xb1, 0x02,
    0x85, 0xe0, 0x09, 0x2f, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0xf0, 0x09, 0x30, 0x95, 0x3f, 0xb1, 0x02,
    0x85, 0xf1, 0x09, 0x31, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0xf2, 0x09, 0x32, 0x95, 0x0f, 0xb1, 0x02,
    0x85, 0xf4, 0x09, 0x35, 0x95, 0x3f, 0xb1, 0x02, 0x85, 0xf5, 0x09, 0x36, 0x95, 0x03, 0xb1, 0x02,
    0xc0,
};

// Feature report 0x20, the firmware's date and version.
static const uint8_t FIRMWARE[] = {
    0x4a, 0x75, 0x6c, 0x20, 0x20, 0x34, 0x20, 0x32, 0x30, 0x32, 0x35, 0x31, 0x30, 0x3a, 0x33, 0x38,
    0x3a, 0x34, 0x30, 0x03, 0x00, 0x0b, 0x00, 0x11, 0x08, 0x00, 0x00, 0x2a, 0x00, 0x10, 0x01, 0x00,
    0x28, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x06, 0x00, 0x00, 0x01,
    0x00, 0x03, 0x00, 0x10, 0x10, 0x03, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static_assert(sizeof HID_REPORT == 289);
static const uint8_t CONFIG[] = {
    9, 2, 41, 0, 1, 1, 0, 0xC0, 250,
    9, 4, 0, 0, 2, 3, 0, 0, 0,   9, 0x21, 0x11, 0x01, 0, 1, 0x22, sizeof HID_REPORT & 0xFF, sizeof HID_REPORT >> 8,
    7, 5, 0x81, 3, 64, 0, 4,     7, 5, 0x01, 3, 64, 0, 4,
};

constexpr unsigned REPORT_SIZE = 63; // report 0x01, without its id

// What the calibration below says one g and one degree per second are.
constexpr float ACCEL_PER_G = 8192, GYRO_PER_DPS = 16;

// A feature report the host asks for, without its id. Returns its length, 0 if there is none.
inline unsigned feature(uint8_t id, const uint8_t (&mac)[6], uint8_t *out, unsigned max)
{
    uint8_t data[63] = {};
    unsigned size = 0;
    const auto put = [&](unsigned at, int v) { data[at] = v & 0xFF, data[at + 1] = v >> 8 & 0xFF; };
    if (id == 0x05) { // motion calibration: no offsets
        size = 40;
        for (int i = 0; i < 3; i++) {
            put(6 + 4 * i, 8640); // gyro at +-540 degrees per second
            put(8 + 4 * i, -8640);
            put(22 + 4 * i, 8192); // accelerometer at +-1 g
            put(24 + 4 * i, -8192);
        }
        put(18, 540);
        put(20, 540);
    } else if (id == 0x09) { // our address
        size = 19;
        for (int i = 0; i < 6; i++)
            data[i] = mac[5 - i];
    } else if (id == 0x20) {
        size = sizeof FIRMWARE;
        std::memcpy(data, FIRMWARE, size);
    }
    if (size > max)
        size = max;
    std::memcpy(out, data, size);
    return size;
}

// Where the fingers are, kept between reports: each new touch gets a new number.
struct Touches {
    bool down[2] = {};
    uint8_t number[2] = {}, next = 0;
};

// `time` counts in thirds of a microsecond.
inline void build_report(uint8_t (&out)[REPORT_SIZE], uint8_t counter, const pro2::Input &in, uint32_t time,
                         Touches &touches)
{
    std::memset(out, 0, sizeof out);
    const auto axis = [](float v) {
        v = v > 1 ? 1 : v < -1 ? -1 : v;
        return static_cast<uint8_t>(std::lround(127.5f + v * 127.5f));
    };
    out[0] = axis(in.left.x);
    out[1] = axis(-in.left.y); // down is positive here
    out[2] = axis(in.right.x);
    out[3] = axis(-in.right.y);
    out[4] = static_cast<uint8_t>(in.zl * 255 + 0.5f);
    out[5] = static_cast<uint8_t>(in.zr * 255 + 0.5f);
    out[6] = counter;

    const bool up = in.buttons & pro2::UP, down = in.buttons & pro2::DOWN, left = in.buttons & pro2::LEFT,
               right = in.buttons & pro2::RIGHT;
    const int x = right - left, y = up - down;
    static const uint8_t HAT[3][3] = {{5, 4, 3}, {6, 8, 2}, {7, 0, 1}}; // [y + 1][x + 1], 8 is none
    out[7] = HAT[y + 1][x + 1];
    // A, B, X and Y are where an Xbox pad has them: cross, circle, square, triangle.
    static const struct { uint32_t from; uint8_t byte, bit; } MAP[] = {
        {pro2::X, 7, 0x10}, {pro2::A, 7, 0x20}, {pro2::B, 7, 0x40}, {pro2::Y, 7, 0x80}, {pro2::L, 8, 0x01},
        {pro2::R, 8, 0x02}, {pro2::ZL, 8, 0x04}, {pro2::ZR, 8, 0x08}, {pro2::MINUS, 8, 0x10},
        {pro2::PLUS, 8, 0x20}, {pro2::LSTICK, 8, 0x40}, {pro2::RSTICK, 8, 0x80}, {pro2::HOME, 9, 0x01},
        {pro2::CAPTURE, 9, 0x02}, // the touchpad's click
        {pro2::C, 9, 0x04},       // mute
    };
    for (const auto &m : MAP)
        if (in.buttons & m.from)
            out[m.byte] |= m.bit;

    const Motion &m = in.motion;
    if (m.valid) {
        const auto put = [&](unsigned at, float v) {
            const float c = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            const int16_t n = static_cast<int16_t>(std::lround(c));
            out[at] = n & 0xFF;
            out[at + 1] = static_cast<uint16_t>(n) >> 8;
        };
        // X right, Y up out of the face, Z toward the player.
        put(15, m.gyro[0] * GYRO_PER_DPS);
        put(17, m.gyro[2] * GYRO_PER_DPS);
        put(19, -m.gyro[1] * GYRO_PER_DPS);
        put(21, m.accel[0] * ACCEL_PER_G);
        put(23, m.accel[2] * ACCEL_PER_G);
        put(25, -m.accel[1] * ACCEL_PER_G);
    }
    for (int i = 0; i < 4; i++)
        out[27 + i] = time >> 8 * i;

    // The left trackpad is the left half of the touchpad and the right one the right half.
    for (int i = 0; i < 2; i++) {
        const Touchpad &t = in.touch[i];
        if (t.touched && !touches.down[i])
            touches.number[i] = touches.next++ & 0x7F;
        touches.down[i] = t.touched;
        const float fx = t.x > 1 ? 1 : t.x < -1 ? -1 : t.x, fy = t.y > 1 ? 1 : t.y < -1 ? -1 : t.y;
        const unsigned px = i * 960 + static_cast<unsigned>((fx + 1) * 479.5f);
        const unsigned py = static_cast<unsigned>((1 - fy) * 539.5f);
        uint8_t *p = out + 32 + 4 * i;
        p[0] = touches.number[i] | (t.touched ? 0 : 0x80);
        if (t.touched) {
            p[1] = px & 0xFF;
            p[2] = px >> 8 | (py & 0x0F) << 4;
            p[3] = py >> 4;
        }
    }
    out[52] = 0x2A; // battery full
}

// Output report 0x02. The strengths stay until the next report that says something about them.
inline bool decode_rumble(const uint8_t *data, size_t size, Rumble &out)
{
    if (size < 5 || data[0] != 0x02 || !(data[1] & 0x01 || (size > 39 && data[39] & 0x04)))
        return false;
    out = {};
    out.high = data[3] * 257; // the small motor on the right
    out.low = data[4] * 257;  // the big one on the left
    return true;
}

} // namespace puckbox::ds
