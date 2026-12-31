// The layer between the controller and the console: applies the settings to what the controller reports, and to the
// vibration going back.
#pragma once
#include <initializer_list>
#include "gamepad.hpp"
#include "pro2_input.hpp"
#include "settings.hpp"

namespace puckbox {

// The console's bit for each Target.
inline constexpr uint32_t TARGET_BITS[] = {
    0,           pro2::A,      pro2::B,      pro2::X,  pro2::Y,    pro2::L,    pro2::R,       pro2::ZL,
    pro2::ZR,    pro2::MINUS,  pro2::PLUS,   pro2::HOME, pro2::CAPTURE, pro2::LSTICK, pro2::RSTICK,
    pro2::UP,    pro2::DOWN,   pro2::LEFT,   pro2::RIGHT, pro2::GL, pro2::GR,  pro2::C,
};
static_assert(sizeof TARGET_BITS / sizeof TARGET_BITS[0] == static_cast<unsigned>(Target::Count));

inline pro2::Input translate(const Gamepad &pad, const Settings &s)
{
    Gamepad p = pad;
    if (p.left_trigger > s.trigger_press) p.press(Button::ZL);
    if (p.right_trigger > s.trigger_press) p.press(Button::ZR);

    pro2::Input out;
    for (unsigned i = 0; i < BUTTON_COUNT; i++)
        if (p.pressed(static_cast<Button>(i)))
            out.buttons |= TARGET_BITS[static_cast<unsigned>(s.mapping[i])];
    out.left = s.trackpads_as_sticks && p.left_pad.touched ? Stick{p.left_pad.x, p.left_pad.y} : p.left;
    out.right = s.trackpads_as_sticks && p.right_pad.touched ? Stick{p.right_pad.x, p.right_pad.y} : p.right;
    out.motion = p.motion;
    if (!s.trackpads_as_sticks)
        out.touch[0] = p.left_pad, out.touch[1] = p.right_pad;
    // A trigger acting as ZL or ZR says how far it is pulled; any other button is all or nothing.
    for (unsigned i = 0; i < BUTTON_COUNT; i++) {
        const Button b = static_cast<Button>(i);
        const float pulled = b == Button::ZL ? pad.left_trigger : b == Button::ZR ? pad.right_trigger : 0;
        const float v = pad.pressed(b) ? 1 : pulled;
        if (s.mapping[i] == Target::ZL && v > out.zl) out.zl = v;
        if (s.mapping[i] == Target::ZR && v > out.zr) out.zr = v;
    }
    return out;
}

inline Rumble translate(const Rumble &r, const Settings &s)
{
    const auto scale = [&](uint16_t v) {
        const float x = v * s.rumble_strength;
        return static_cast<uint16_t>(x <= 0 ? 0 : x >= 65535 ? 65535 : x);
    };
    Rumble out = r;
    out.low = scale(r.low);
    out.high = scale(r.high);
    for (Tone *t : {&out.left.low, &out.left.high, &out.right.low, &out.right.high})
        t->strength = scale(t->strength);
    return out;
}

} // namespace puckbox
