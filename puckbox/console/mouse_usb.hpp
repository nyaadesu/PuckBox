// USB descriptors for the mouse test: a plain three button mouse, either as a third interface on the Pro Controller 2
// or as a device of its own.
#pragma once
#include <cstdint>
#include <cstring>

#include "pro2_protocol.hpp"

namespace puckbox::mouse {

static const uint8_t HID_REPORT[] = {
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00,             // mouse, pointer
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,             // buttons 1 to 3
    0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x03, // and padding
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7f, // x, y, wheel
    0x75, 0x08, 0x95, 0x03, 0x81, 0x06, 0xc0, 0xc0,
};
constexpr unsigned REPORT_SIZE = 4; // buttons, x, y, wheel

// On its own it must not look like a controller: Espressif's vendor ID and a product ID for testing.
static const uint8_t DEVICE[18] = {18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x3A, 0x30, 0x04, 0x40, 0x00, 0x01, 1, 2, 3, 1};

// Interface number, then endpoint 0x81 or 0x83 as a boot mouse.
#define PUCK_MOUSE_INTERFACE(number, endpoint)                                                     \
    9, 4, number, 0, 1, 3, 1, 2, 0, 9, 0x21, 0x11, 0x01, 0, 1, 0x22,                               \
        sizeof puckbox::mouse::HID_REPORT, 0, 7, 5, endpoint, 3, 8, 0, 4

static const uint8_t CONFIG[] = {9, 2, 34, 0, 1, 1, 0, 0xA0, 50, PUCK_MOUSE_INTERFACE(0, 0x81)};

// The Pro Controller 2's configuration with the mouse added after its two interfaces.
constexpr unsigned BESIDE_SIZE = sizeof pro2::CONFIG + 25;
inline const uint8_t *beside()
{
    static uint8_t out[BESIDE_SIZE];
    static const uint8_t added[] = {PUCK_MOUSE_INTERFACE(2, 0x83)};
    static_assert(sizeof added == 25);
    std::memcpy(out, pro2::CONFIG, sizeof pro2::CONFIG);
    std::memcpy(out + sizeof pro2::CONFIG, added, sizeof added);
    out[2] = BESIDE_SIZE;
    out[4] = 3; // interfaces
    return out;
}

} // namespace puckbox::mouse
