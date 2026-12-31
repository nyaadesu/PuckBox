// What the console side is given to send: a Pro Controller 2's controls, and what other kinds of controller have
// besides. It knows nothing about which controller they came from.
#pragma once
#include <cstdint>

#include "gamepad.hpp"

namespace puckbox::pro2 {

// The three button bytes of the input report (bytes 2, 3 and 4), lowest first.
enum Button : uint32_t {
    B = 0x000001, A = 0x000002, Y = 0x000004, X = 0x000008, R = 0x000010, ZR = 0x000020, PLUS = 0x000040,
    RSTICK = 0x000080,
    DOWN = 0x000100, RIGHT = 0x000200, LEFT = 0x000400, UP = 0x000800, L = 0x001000, ZL = 0x002000,
    MINUS = 0x004000, LSTICK = 0x008000,
    HOME = 0x010000, CAPTURE = 0x020000, GR = 0x040000, GL = 0x080000, C = 0x100000,
};

struct Input {
    uint32_t buttons = 0;
    Stick left, right;
    Motion motion;
    float zl = 0, zr = 0; // how far ZL and ZR are pulled, 0..1, for modes with analog triggers
    Touchpad touch[2];    // left and right, when they are not moving the sticks
};

} // namespace puckbox::pro2
