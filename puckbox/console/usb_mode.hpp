// Which controller PuckBox is to whatever it is plugged into.
#pragma once
#include <cstdint>

namespace puckbox {

// Stored in flash and sent to the settings page as these numbers, so new ones go at the end.
enum class UsbMode : uint8_t {
    Switch2,   // Pro Controller 2
    Switch1,   // the first Switch's Pro Controller
    XInput,    // Xbox 360 controller, as PCs know it
    DualSense, // PS5 controller, as PCs know it
    Count
};

} // namespace puckbox
