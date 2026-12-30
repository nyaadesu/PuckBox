// The Bluetooth advertisement that wakes a Switch 2: a Pro Controller 2 asking for the console it is paired with.
// Format from Pico-NS2-Waker (https://github.com/david419kr/Pico-NS2-Waker, MIT license, see NOTICES.md).
#pragma once
#include <cstdint>
#include <cstring>

namespace puckbox {

// `console` is its Bluetooth address, least significant byte first, as learned over USB.
inline void wake_signal(const uint8_t console[6], uint8_t (&out)[31])
{
    static constexpr uint8_t HEAD[17] = {0x02, 0x01, 0x06, 0x1B, 0xFF, 0x53, 0x05, 0x01, 0x00, 0x03,
                                         0x7E, 0x05, 0x69, 0x20, 0x00, 0x01, 0x81};
    std::memset(out, 0, sizeof out);
    std::memcpy(out, HEAD, sizeof HEAD);
    std::memcpy(out + 17, console, 6);
    out[23] = 0x0F;
}

} // namespace puckbox
