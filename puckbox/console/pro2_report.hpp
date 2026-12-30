// The Pro Controller 2's input report (id 0x09, 63 bytes without the id).
// Layout from espp's switch2_pro component (https://github.com/esp-cpp/espp, MIT license, see NOTICES.md), and the
// motion block's place from PicoSwitch2 (Apache-2.0).
#pragma once
#include <cstdint>
#include <cstring>

#include "pro2_input.hpp"

namespace puckbox::pro2 {

constexpr unsigned REPORT_SIZE = 63, MOTION_SIZE = 30;

// Centre and reach of each stick axis. These are the calibration the board gives the console (STICK_LEFT and
// STICK_RIGHT in pro2_protocol.hpp), so a fully pushed stick reads as fully pushed.
struct StickRange { uint16_t x, y, x_up, y_up, x_down, y_down; };
constexpr StickRange LEFT_RANGE = {1962, 2082, 1642, 1529, 1587, 1574};
constexpr StickRange RIGHT_RANGE = {2126, 2121, 1518, 1626, 1612, 1600};

inline uint16_t axis12(float v, uint16_t centre, uint16_t up, uint16_t down)
{
    v = v > 1 ? 1 : v < -1 ? -1 : v;
    return static_cast<uint16_t>(centre + v * (v < 0 ? down : up) + 0.5f);
}

inline void pack_stick(uint8_t *out, const Stick &s, const StickRange &r)
{
    const uint16_t x = axis12(s.x, r.x, r.x_up, r.x_down), y = axis12(s.y, r.y, r.y_up, r.y_down);
    out[0] = x & 0xFF;
    out[1] = (x >> 8) | (y & 0x0F) << 4;
    out[2] = y >> 4;
}

// `motion` is a MOTION_SIZE block, or null when there is none.
inline void build_report(uint8_t (&out)[REPORT_SIZE], uint8_t counter, uint32_t buttons, const Stick &left,
                         const Stick &right, const uint8_t *motion)
{
    std::memset(out, 0, sizeof out);
    out[0] = counter;
    out[1] = 0x23; // full battery, powered over USB
    out[2] = buttons;
    out[3] = buttons >> 8;
    out[4] = buttons >> 16;
    pack_stick(out + 5, left, LEFT_RANGE);
    pack_stick(out + 8, right, RIGHT_RANGE);
    out[0x0B] = 0x30;
    if (motion) {
        out[0x0E] = MOTION_SIZE;
        std::memcpy(out + 0x0F, motion, MOTION_SIZE);
    }
}

} // namespace puckbox::pro2
