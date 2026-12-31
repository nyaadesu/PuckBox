// Settings as bytes, for flash and for the settings page (web/index.html reads and writes the same layout):
//   0  version (1)
//   1  trackpads as sticks, 0 or 1
//   2  trigger press, percent, 1..99
//   3  vibration strength, percent, 0..250: above 100 is stronger than the console asks for
//   4  number of buttons
//   5  one Target per button, in the order of gamepad.hpp
#pragma once
#include <cstddef>
#include <cstdint>

#include "settings.hpp"

namespace puckbox {

constexpr uint8_t SETTINGS_VERSION = 1;
constexpr size_t SETTINGS_SIZE = 5 + BUTTON_COUNT;

inline void encode(const Settings &s, uint8_t (&out)[SETTINGS_SIZE])
{
    out[0] = SETTINGS_VERSION;
    out[1] = s.trackpads_as_sticks;
    out[2] = static_cast<uint8_t>(s.trigger_press * 100 + 0.5f);
    out[3] = static_cast<uint8_t>(s.rumble_strength * 100 + 0.5f);
    out[4] = BUTTON_COUNT;
    for (unsigned i = 0; i < BUTTON_COUNT; i++)
        out[5 + i] = static_cast<uint8_t>(s.mapping[i]);
}

// False, leaving `out` as it was, if any of it is not understood. Data saved before buttons were added is
// shorter: the new buttons keep their defaults.
inline bool decode(const uint8_t *data, size_t size, Settings &out)
{
    if (size < 5 || data[0] != SETTINGS_VERSION || data[1] > 1 || data[2] < 1 || data[2] > 99 || data[3] > 250 ||
        data[4] > BUTTON_COUNT || size != 5u + data[4])
        return false;
    Settings s;
    s.trackpads_as_sticks = data[1];
    s.trigger_press = data[2] / 100.0f;
    s.rumble_strength = data[3] / 100.0f;
    for (unsigned i = 0; i < data[4]; i++) {
        if (data[5 + i] >= static_cast<uint8_t>(Target::Count))
            return false;
        s.mapping[i] = static_cast<Target>(data[5 + i]);
    }
    out = s;
    return true;
}

} // namespace puckbox
