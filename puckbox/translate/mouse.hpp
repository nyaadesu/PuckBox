// Mouse test: the right trackpad as a USB mouse. The right trigger is the left button and the right bumper the right
// one, and while this is on they are kept from the controller the console sees.
#pragma once
#include <cstdint>

#include "gamepad.hpp"
#include "usb_mode.hpp"

namespace puckbox {

// Stored in flash and sent to the settings page as these numbers.
enum class MouseMode : uint8_t {
    Off,
    Beside, // a mouse as well as the controller
    Only,   // the console sees only a mouse
};

struct MouseMove {
    uint8_t buttons = 0; // 1 left, 2 right
    int dx = 0, dy = 0;  // down is positive, as a mouse has it
};

// Where there is a mouse at all: "mouse only" belongs to the Switch 2 type, and a mouse next to the controller also
// goes with the first Switch's.
inline bool mouse_active(UsbMode type, MouseMode mode)
{
    return (type == UsbMode::Switch2 && mode != MouseMode::Off) ||
           (type == UsbMode::Switch1 && mode == MouseMode::Beside);
}

class TrackpadMouse {
public:
    static constexpr float COUNTS = 600; // for half the pad's width

    MouseMove update(const Gamepad &pad, float trigger_press)
    {
        MouseMove out;
        if (pad.right_trigger > trigger_press || pad.pressed(Button::ZR))
            out.buttons |= 1;
        if (pad.pressed(Button::R))
            out.buttons |= 2;
        const Touchpad &t = pad.right_pad;
        if (t.touched && touched_) { // a finger landing somewhere else is not a move
            rest_x_ += (t.x - last_x_) * COUNTS;
            rest_y_ += (last_y_ - t.y) * COUNTS;
            out.dx = static_cast<int>(rest_x_);
            out.dy = static_cast<int>(rest_y_);
            rest_x_ -= out.dx;
            rest_y_ -= out.dy;
        } else {
            rest_x_ = rest_y_ = 0;
        }
        touched_ = t.touched;
        last_x_ = t.x;
        last_y_ = t.y;
        return out;
    }

    // What is left for the controller once the mouse has taken its part.
    static Gamepad rest(Gamepad pad)
    {
        pad.right_pad = {};
        pad.right_trigger = 0;
        pad.press(Button::ZR, false);
        pad.press(Button::R, false);
        return pad;
    }

private:
    bool touched_ = false;
    float last_x_ = 0, last_y_ = 0, rest_x_ = 0, rest_y_ = 0;
};

} // namespace puckbox
