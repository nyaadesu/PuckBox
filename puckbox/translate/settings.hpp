// Everything adjustable about how a controller becomes a Switch 2 Pro Controller, in one place. The defaults are
// here; the settings page changes them at run time (see settings_wire.hpp).
#pragma once
#include <cstdint>

#include "gamepad.hpp"

namespace puckbox {

// What a controller button can act as. The settings page and the saved settings use these numbers, so new ones
// go at the end.
enum class Target : uint8_t {
    None, A, B, X, Y, L, R, ZL, ZR, Minus, Plus, Home, Capture, LStick, RStick, Up, Down, Left, Right, GL, GR, C,
    Count
};

constexpr unsigned BUTTON_COUNT = static_cast<unsigned>(Button::Count);

struct Settings {
    // Indexed by Button, in the order of gamepad.hpp.
    Target mapping[BUTTON_COUNT] = {
        Target::A,      Target::B,      Target::X,    Target::Y,      Target::L,      Target::R,
        Target::ZL,     Target::ZR,     Target::Minus, Target::Plus,  Target::Home,   Target::Capture,
        Target::LStick, Target::RStick, Target::Up,   Target::Down,   Target::Left,   Target::Right,
        Target::GL,     Target::GR,   // L4, R4
        Target::None,   Target::C,    // L5 is free, R5 is the C button
    };
    bool trackpads_as_sticks = true; // a finger on a trackpad takes over from that side's stick
    float trigger_press = 0.25f;     // how far a trigger is pulled before it counts
    float rumble_strength = 1.0f;    // 0 turns vibration off
};

} // namespace puckbox
