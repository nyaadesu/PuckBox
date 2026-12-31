// The first Switch's wired Pro Controller (057E:2009): descriptors, replies, input report and vibration.
//
// The report descriptor, the calibration data and the order of the exchange come from GP2040-CE
// (https://github.com/OpenStickCommunity/GP2040-CE, MIT license, see NOTICES.md), rewritten here. The vibration and
// motion formats are facts from https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gamepad.hpp"
#include "pro2_input.hpp"

namespace puckbox::sw {

static const uint8_t DEVICE[18] = {18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x7E, 0x05, 0x09, 0x20, 0x10, 0x02, 1, 2, 3, 1};
static const uint8_t HID_REPORT[] = {
    0x05, 0x01, 0x15, 0x00, 0x09, 0x04, 0xa1, 0x01, 0x85, 0x30, 0x05, 0x01, 0x05, 0x09, 0x19, 0x01,
    0x29, 0x0a, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0a, 0x55, 0x00, 0x65, 0x00, 0x81, 0x02,
    0x05, 0x09, 0x19, 0x0b, 0x29, 0x0e, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
    0x75, 0x01, 0x95, 0x02, 0x81, 0x03, 0x0b, 0x01, 0x00, 0x01, 0x00, 0xa1, 0x00, 0x0b, 0x30, 0x00,
    0x01, 0x00, 0x0b, 0x31, 0x00, 0x01, 0x00, 0x0b, 0x32, 0x00, 0x01, 0x00, 0x0b, 0x35, 0x00, 0x01,
    0x00, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x75, 0x10, 0x95, 0x04, 0x81, 0x02, 0xc0, 0x0b,
    0x39, 0x00, 0x01, 0x00, 0x15, 0x00, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3b, 0x01, 0x65, 0x14, 0x75,
    0x04, 0x95, 0x01, 0x81, 0x02, 0x05, 0x09, 0x19, 0x0f, 0x29, 0x12, 0x15, 0x00, 0x25, 0x01, 0x75,
    0x01, 0x95, 0x04, 0x81, 0x02, 0x75, 0x08, 0x95, 0x34, 0x81, 0x03, 0x06, 0x00, 0xff, 0x85, 0x21,
    0x09, 0x01, 0x75, 0x08, 0x95, 0x3f, 0x81, 0x03, 0x85, 0x81, 0x09, 0x02, 0x75, 0x08, 0x95, 0x3f,
    0x81, 0x03, 0x85, 0x01, 0x09, 0x03, 0x75, 0x08, 0x95, 0x3f, 0x91, 0x83, 0x85, 0x10, 0x09, 0x04,
    0x75, 0x08, 0x95, 0x3f, 0x91, 0x83, 0x85, 0x80, 0x09, 0x05, 0x75, 0x08, 0x95, 0x3f, 0x91, 0x83,
    0x85, 0x82, 0x09, 0x06, 0x75, 0x08, 0x95, 0x3f, 0x91, 0x83, 0xc0,
};
static_assert(sizeof HID_REPORT == 203);
static const uint8_t CONFIG[] = {
    9, 2, 41, 0, 1, 1, 0, 0xA0, 250,
    9, 4, 0, 0, 2, 3, 0, 0, 0,   9, 0x21, 0x11, 0x01, 0, 1, 0x22, sizeof HID_REPORT, 0,
    7, 5, 0x81, 3, 64, 0, 8,     7, 5, 0x01, 3, 64, 0, 8,
};

constexpr unsigned REPORT_SIZE = 64, SAMPLES = 3;

// What the calibration below says one g and one degree per second are.
constexpr float ACCEL_PER_G = 4096, GYRO_PER_DPS = 13371.0f / 936;

struct State {
    uint8_t mac[6];         // ours, first byte first
    bool streaming = false; // the host wants input reports
};

inline void put16(uint8_t *p, float v)
{
    const float c = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    const int16_t n = static_cast<int16_t>(std::lround(c));
    p[0] = n & 0xFF;
    p[1] = static_cast<uint16_t>(n) >> 8;
}

// One motion sample as the controller sends it: X away from the player, Y to their left, Z up.
inline void pack_motion(uint8_t *out, const Motion &m)
{
    std::memset(out, 0, 12);
    if (!m.valid)
        return;
    put16(out + 0, m.accel[1] * ACCEL_PER_G);
    put16(out + 2, -m.accel[0] * ACCEL_PER_G);
    put16(out + 4, m.accel[2] * ACCEL_PER_G);
    put16(out + 6, m.gyro[1] * GYRO_PER_DPS);
    put16(out + 8, -m.gyro[0] * GYRO_PER_DPS);
    put16(out + 10, m.gyro[2] * GYRO_PER_DPS);
}

// The battery, buttons and sticks, ten bytes, as every input report starts.
inline void pack_controls(uint8_t *out, const pro2::Input &in)
{
    static const struct { uint32_t from; uint8_t byte, bit; } MAP[] = {
        {pro2::Y, 0, 0x01}, {pro2::X, 0, 0x02}, {pro2::B, 0, 0x04}, {pro2::A, 0, 0x08}, {pro2::R, 0, 0x40},
        {pro2::ZR, 0, 0x80}, {pro2::MINUS, 1, 0x01}, {pro2::PLUS, 1, 0x02}, {pro2::RSTICK, 1, 0x04},
        {pro2::LSTICK, 1, 0x08}, {pro2::HOME, 1, 0x10}, {pro2::CAPTURE, 1, 0x20}, {pro2::DOWN, 2, 0x01},
        {pro2::UP, 2, 0x02}, {pro2::RIGHT, 2, 0x04}, {pro2::LEFT, 2, 0x08}, {pro2::L, 2, 0x40}, {pro2::ZL, 2, 0x80},
    };
    std::memset(out, 0, 10);
    out[0] = 0x81; // full battery, powered over USB
    for (const auto &m : MAP)
        if (in.buttons & m.from)
            out[1 + m.byte] |= m.bit;
    out[2] |= 0x80; // in a charging grip, which is how a wired one reports
    const auto stick = [](uint8_t *p, const Stick &s) { // the calibration below: 2048, and 1700 either way
        const auto axis = [](float v) {
            v = v > 1 ? 1 : v < -1 ? -1 : v;
            return static_cast<uint16_t>(2048 + v * 1700 + 0.5f);
        };
        const uint16_t x = axis(s.x), y = axis(s.y);
        p[0] = x & 0xFF;
        p[1] = (x >> 8) | (y & 0x0F) << 4;
        p[2] = y >> 4;
    };
    stick(out + 4, in.left);
    stick(out + 7, in.right);
}

// Report 0x30. `samples` are three motion samples 5 ms apart, oldest first.
inline void build_report(uint8_t (&out)[REPORT_SIZE], uint8_t timer, const pro2::Input &in,
                         const Motion (&samples)[SAMPLES])
{
    std::memset(out, 0, sizeof out);
    out[0] = 0x30;
    out[1] = timer;
    pack_controls(out + 2, in);
    out[12] = 0x09;
    for (unsigned i = 0; i < SAMPLES; i++)
        pack_motion(out + 13 + 12 * i, samples[i]);
}

// The parts of the controller's memory a console or a PC reads. Everything else is erased (0xFF).
inline void read_flash(uint32_t at, uint8_t *out, unsigned size)
{
    static const uint8_t COLOURS[] = {0x32, 0x32, 0x32, 0xFF, 0xFF, 0xFF, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32};
    static const uint8_t MOTION[24] = {0, 0, 0, 0, 0, 0, 0x00, 0x40, 0x00, 0x40, 0x00, 0x40,
                                       0, 0, 0, 0, 0, 0, 0x3B, 0x34, 0x3B, 0x34, 0x3B, 0x34};
    static const uint8_t STICKS[18] = {0xa4, 0x46, 0x6a, 0x00, 0x08, 0x80, 0xa4, 0x46, 0x6a,
                                       0x00, 0x08, 0x80, 0xa4, 0x46, 0x6a, 0xa4, 0x46, 0x6a};
    static const uint8_t PARAMS[] = { // 0x6080: how the controller lies flat, then each stick's dead zone and shape
        0x50, 0xFD, 0x00, 0x00, 0xC6, 0x0F,
        0x0F, 0x30, 0x61, 0xAE, 0x90, 0xD9, 0xD4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xC7, 0x79, 0x9C, 0x33, 0x36, 0x63,
        0x0F, 0x30, 0x61, 0xAE, 0x90, 0xD9, 0xD4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xC7, 0x79, 0x9C, 0x33, 0x36, 0x63,
    };
    static const uint8_t TYPE[] = {0x03, 0xA0}, COLOUR_FLAG[] = {0x02}, AFTER[] = {0x01};
    static const struct { uint32_t at; const uint8_t *data; unsigned size; } BLOCKS[] = {
        {0x6012, TYPE, sizeof TYPE},       {0x601B, COLOUR_FLAG, 1},          {0x6020, MOTION, sizeof MOTION},
        {0x603D, STICKS, sizeof STICKS},   {0x6050, COLOURS, sizeof COLOURS}, {0x605C, AFTER, 1},
        {0x6080, PARAMS, sizeof PARAMS},
    };
    std::memset(out, 0xFF, size);
    for (const auto &b : BLOCKS)
        for (unsigned i = 0; i < b.size; i++)
            if (b.at + i >= at && b.at + i - at < size)
                out[b.at + i - at] = b.data[i];
}

// What to send back for an output report, or false for nothing. `controls` are the latest, which replies carry too.
inline bool answer(State &s, const uint8_t *q, size_t size, uint8_t timer, const pro2::Input &controls,
                   uint8_t (&out)[REPORT_SIZE])
{
    std::memset(out, 0, sizeof out);
    if (size >= 2 && q[0] == 0x80) { // the USB handshake
        out[0] = 0x81;
        out[1] = q[1];
        if (q[1] == 0x01) {
            out[3] = 0x03; // a Pro Controller
            for (int i = 0; i < 6; i++)
                out[4 + i] = s.mac[5 - i];
            return true;
        }
        if (q[1] == 0x04 || q[1] == 0x05) { // start and stop talking over USB only
            s.streaming = q[1] == 0x04;
            return false;
        }
        return q[1] == 0x02 || q[1] == 0x03;
    }
    if (size < 11 || q[0] != 0x01) // 0x10 is vibration alone
        return false;
    const uint8_t command = q[10];
    out[0] = 0x21;
    out[1] = timer;
    pack_controls(out + 2, controls);
    out[13] = 0x80;
    out[14] = command;
    uint8_t *data = out + 15;
    switch (command) {
    case 0x01: // Bluetooth pairing
        out[13] = 0x81;
        data[0] = 0x03;
        break;
    case 0x02: // device info
        out[13] = 0x82;
        data[0] = 0x04, data[1] = 0x91, data[2] = 0x03, data[3] = 0x02;
        std::memcpy(data + 4, s.mac, 6);
        data[10] = 0x01, data[11] = 0x02;
        break;
    case 0x03: // input report mode
        if (size > 11 && q[11] == 0x30)
            s.streaming = true;
        break;
    case 0x04: // how long buttons have been held
        out[13] = 0x83;
        break;
    case 0x10: { // read flash: address, length
        if (size < 16 || q[15] > 0x1D)
            return false;
        out[13] = 0x90;
        std::memcpy(data, q + 11, 5);
        read_flash(q[11] | q[12] << 8 | q[13] << 16 | static_cast<uint32_t>(q[14]) << 24, data + 5, q[15]);
        break;
    }
    case 0x31: // player lights
        out[13] = 0xB0;
        data[0] = 0x01;
        break;
    case 0x50: // battery voltage
        out[13] = 0xD0;
        data[0] = 0x83, data[1] = 0x06;
        break;
    }
    return true;
}

// Vibration, in reports 0x01 and 0x10: four bytes for each side, each a high and a low pitched tone.
inline bool decode_rumble(const uint8_t *data, size_t size, Rumble &out)
{
    if (size < 10 || (data[0] != 0x01 && data[0] != 0x10))
        return false;
    const auto strength = [](int code) { // 0..100 on the wire
        const float a = code <= 0    ? 0.0f
                        : code < 16  ? 0.12f * code / 16
                        : code < 32  ? std::exp2(code / 16.0f) / 17
                                     : std::exp2(code / 32.0f) / 8.7f;
        return static_cast<uint16_t>(a >= 1 ? 65535 : a * 65535);
    };
    const auto pitch = [](int code) { return static_cast<uint16_t>(10 * std::exp2(code / 32.0f) + 0.5f); };
    Rumble r;
    for (int side = 0; side < 2; side++) {
        const uint8_t *p = data + 2 + 4 * side;
        Grip &grip = side ? r.right : r.left;
        grip.high = {pitch((p[0] | (p[1] & 1) << 8) / 4 + 0x60), strength(p[1] >> 1)};
        grip.low = {pitch((p[2] & 0x7F) + 0x40), strength((p[3] - 0x40) * 2 + (p[2] >> 7))};
        if (grip.high.strength > r.high) r.high = grip.high.strength;
        if (grip.low.strength > r.low) r.low = grip.low.strength;
    }
    out = r;
    return true;
}

} // namespace puckbox::sw
