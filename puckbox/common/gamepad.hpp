// The language the three layers share. Controller drivers fill a Gamepad in; nothing outside controllers/ knows
// which controller is connected.
#pragma once
#include <cstdint>

namespace puckbox {

enum class Button : uint8_t {
    A, B, X, Y, L, R, ZL, ZR, Minus, Plus, Home, Capture, LStick, RStick, Up, Down, Left, Right,
    L4, R4, L5, R5, // back paddles, top pair and bottom pair
    Count
};

struct Stick { float x = 0, y = 0; };                              // -1..1, right and up are positive
struct Touchpad { bool touched = false; float x = 0, y = 0; };     // same scale as a stick

// Axes as seen by someone holding the controller: X to the right, Y away from them, Z up.
struct Motion {
    bool valid = false;
    uint32_t time_us = 0;       // the sensor's own clock, wraps
    float accel[3] = {0, 0, 0}; // g
    float gyro[3] = {0, 0, 0};  // degrees per second
};

// Vibration. Strengths are 0..65535.
struct Tone { uint16_t hz = 0, strength = 0; };
struct Grip { Tone low, high; }; // one side of the controller: a low and a high pitched part at the same time
struct Rumble {
    uint16_t low = 0, high = 0; // all a controller with two plain motors needs
    Grip left, right;           // the detail behind them, for one that can play pitches; all zero if there is none

    bool has_tones() const
    {
        return left.low.strength || left.high.strength || right.low.strength || right.high.strength;
    }
};

struct Gamepad {
    uint32_t buttons = 0;
    Stick left, right;
    float left_trigger = 0, right_trigger = 0; // 0..1
    Touchpad left_pad, right_pad;
    Motion motion;

    bool pressed(Button b) const { return buttons >> static_cast<unsigned>(b) & 1; }
    void press(Button b, bool down = true)
    {
        const uint32_t bit = 1u << static_cast<unsigned>(b);
        buttons = down ? buttons | bit : buttons & ~bit;
    }
};

} // namespace puckbox
