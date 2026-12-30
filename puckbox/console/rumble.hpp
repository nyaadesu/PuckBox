// Vibration from the console: output report 0x02 carries 16 bytes for the left side and 16 for the right.
// Decoding changed from espp's switch2_pro_rumble.hpp (https://github.com/esp-cpp/espp, MIT license, see NOTICES.md).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "gamepad.hpp"

namespace puckbox {

// A ten bit frequency code in Hz. Nintendo has not published this. It is the community's measurement, as given in
// https://github.com/x-iso/FlexInput (crates/joycon2/src/rumble.rs): code = 96 * log2(Hz / 10).
inline uint16_t rumble_hz(unsigned code) { return static_cast<uint16_t>(10.0f * std::exp2(code / 96.0f) + 0.5f); }

// `data` starts at the report id. False if this is not a vibration report.
inline bool decode_rumble(const uint8_t *data, size_t size, Rumble &out)
{
    if (size < 33 || data[0] != 0x02)
        return false;
    Rumble r;
    bool any = false;
    const auto wide = [](unsigned v) { return static_cast<uint16_t>(v << 6 | v >> 4); }; // 10 bits to 16
    for (int side = 0; side < 2; side++) {
        const uint8_t *s = data + 1 + 16 * side;
        const unsigned groups = (s[0] >> 4) & 3;
        if ((s[0] & 0xC0) != 0x40 || !groups)
            continue;
        any = true;
        // The groups follow each other within a few milliseconds, faster than a controller is told: keep the
        // strongest.
        Grip &grip = side ? r.right : r.left;
        for (unsigned g = 0; g < groups; g++) {
            const uint8_t *p = s + 1 + 5 * g;
            const unsigned h = (p[1] >> 2) | (p[2] & 0x0F) << 6; // 10 bits each
            const unsigned l = (p[3] >> 6) | p[4] << 2;
            if (wide(h) > grip.high.strength)
                grip.high = {rumble_hz(p[0] | (p[1] & 0x03) << 8), wide(h)};
            if (wide(l) > grip.low.strength)
                grip.low = {rumble_hz((p[2] >> 4) | (p[3] & 0x3F) << 4), wide(l)};
        }
        if (grip.high.strength > r.high) r.high = grip.high.strength;
        if (grip.low.strength > r.low) r.low = grip.low.strength;
    }
    if (!any)
        return false;
    out = r;
    return true;
}

// Besides vibration reports, the console asks for one of the controller's built-in samples (command 0x0A, sub 0x02):
// "Search for Controllers" and the buzz on connecting work that way. The numbers are from
// https://github.com/ndeadly/switch2_controller_research/blob/master/commands.md, the strengths and timings are ours.
// What `id` feels like `ms` after it was asked for. 0 is silence, also once the sample is over.
inline Rumble sample_rumble(uint8_t id, uint32_t ms)
{
    const auto pulses = [ms](uint32_t on, uint32_t off, uint32_t count) {
        return ms < count * (on + off) && ms % (on + off) < on;
    };
    switch (id) {
    case 1: return pulses(1000, 0, 1) ? Rumble{0xC000, 0} : Rumble{};      // low buzz
    case 2: return pulses(300, 150, 3) ? Rumble{0, 0xFFFF} : Rumble{};     // search for controllers
    case 3: return pulses(50, 80, 2) ? Rumble{0x5000, 0x5000} : Rumble{};  // connected: click, click
    case 5: return pulses(50, 80, 2) ? Rumble{0x9000, 0x9000} : Rumble{};  // the same, stronger
    case 4: return pulses(100, 100, 3) ? Rumble{0, 0xA000} : Rumble{};     // beeps
    case 6:
    case 7: return pulses(100, 0, 1) ? Rumble{0, 0xA000} : Rumble{};       // short beep
    default: return {};
    }
}

} // namespace puckbox
