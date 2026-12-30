// Vibration from the console: output report 0x02 carries 16 bytes for the left side and 16 for the right.
// Decoding changed from espp's switch2_pro_rumble.hpp (https://github.com/esp-cpp/espp, MIT license, see NOTICES.md).
#pragma once
#include <cstddef>
#include <cstdint>

#include "gamepad.hpp"

namespace puckbox {

// `data` starts at the report id. False if this is not a vibration report.
inline bool decode_rumble(const uint8_t *data, size_t size, Rumble &out)
{
    if (size < 33 || data[0] != 0x02)
        return false;
    uint16_t low = 0, high = 0;
    bool any = false;
    for (int side = 0; side < 2; side++) {
        const uint8_t *s = data + 1 + 16 * side;
        const unsigned groups = (s[0] >> 4) & 3;
        if ((s[0] & 0xC0) != 0x40 || !groups)
            continue;
        any = true;
        for (unsigned g = 0; g < groups; g++) {
            const uint8_t *p = s + 1 + 5 * g;
            const uint16_t h = (p[1] >> 2) | (p[2] & 0x0F) << 6; // 10 bits
            const uint16_t l = (p[3] >> 6) | p[4] << 2;
            if (h > high) high = h;
            if (l > low) low = l;
        }
    }
    if (!any)
        return false;
    out = {static_cast<uint16_t>(low << 6 | low >> 4), static_cast<uint16_t>(high << 6 | high >> 4)};
    return true;
}

} // namespace puckbox
