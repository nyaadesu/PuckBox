// A wired Xbox 360 controller (045E:028E), which Windows, Linux and the Steam Deck know as XInput. It has no motion
// sensor. An Xbox console would also ask for proof that it is genuine, which this does not give.
//
// The descriptors are the control interface of GP2040-CE's (https://github.com/OpenStickCommunity/GP2040-CE, MIT
// license, see NOTICES.md).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gamepad.hpp"
#include "pro2_input.hpp"

namespace puckbox::xinput {

static const uint8_t DEVICE[18] = {18,   1,    0x00, 0x02, 0xFF, 0xFF, 0xFF, 64, 0x5E,
                                   0x04, 0x8E, 0x02, 0x14, 0x01, 1,    2,    3,  1};
static const uint8_t CONFIG[] = {
    9, 2, 49, 0, 1, 1, 0, 0xA0, 250,
    9, 4, 0, 0, 2, 0xFF, 0x5D, 0x01, 0,
    17, 0x21, 0x00, 0x01, 0x01, 0x25, 0x81, 0x14, 0, 0, 0, 0, 0x13, 0x02, 0x08, 0, 0,
    7, 5, 0x81, 3, 32, 0, 4,
    7, 5, 0x02, 3, 32, 0, 8,
};

constexpr unsigned REPORT_SIZE = 20;

inline void build_report(uint8_t (&out)[REPORT_SIZE], const pro2::Input &in)
{
    std::memset(out, 0, sizeof out);
    out[1] = REPORT_SIZE;
    static const struct { uint32_t from; uint8_t byte, bit; } MAP[] = {
        {pro2::UP, 2, 0x01}, {pro2::DOWN, 2, 0x02}, {pro2::LEFT, 2, 0x04}, {pro2::RIGHT, 2, 0x08},
        {pro2::PLUS, 2, 0x10}, {pro2::MINUS, 2, 0x20}, {pro2::LSTICK, 2, 0x40}, {pro2::RSTICK, 2, 0x80},
        {pro2::L, 3, 0x01}, {pro2::R, 3, 0x02}, {pro2::HOME, 3, 0x04}, {pro2::A, 3, 0x10}, {pro2::B, 3, 0x20},
        {pro2::X, 3, 0x40}, {pro2::Y, 3, 0x80},
    };
    for (const auto &m : MAP)
        if (in.buttons & m.from)
            out[m.byte] |= m.bit;
    out[4] = static_cast<uint8_t>(in.zl * 255 + 0.5f);
    out[5] = static_cast<uint8_t>(in.zr * 255 + 0.5f);
    const float axes[4] = {in.left.x, in.left.y, in.right.x, in.right.y};
    for (int i = 0; i < 4; i++) {
        const float v = axes[i] > 1 ? 1 : axes[i] < -1 ? -1 : axes[i];
        const int16_t n = static_cast<int16_t>(std::lround(v * 32767));
        out[6 + 2 * i] = n & 0xFF;
        out[7 + 2 * i] = static_cast<uint16_t>(n) >> 8;
    }
}

// 00 08 00 big small: the two motors, until told otherwise. Other packets set the lights.
inline bool decode_rumble(const uint8_t *data, size_t size, Rumble &out)
{
    if (size < 5 || data[0] != 0x00 || data[1] != 0x08)
        return false;
    out = {};
    out.low = data[3] * 257;
    out.high = data[4] * 257;
    return true;
}

} // namespace puckbox::xinput
