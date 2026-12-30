// The interface a controller module implements. A driver only translates: it says which Bluetooth device is
// its own, which characteristics to listen to, and how to read and write them. Scanning, pairing, reconnecting
// and everything about the console stay outside it.
#pragma once
#include <cstddef>
#include <cstdint>

#include "gamepad.hpp"

namespace puckbox {

using Uuid = uint8_t[16]; // least significant byte first, as Bluetooth sends it

struct Characteristic {
    Uuid uuid;
    uint16_t handle;
};

struct Advert {
    const char *name; // "" if none
};

// The connection to the controller, provided by the Bluetooth code.
class Link {
public:
    virtual void subscribe(uint16_t handle) = 0;
    virtual void write(uint16_t handle, const uint8_t *data, size_t size, bool want_response) = 0;
};

class ControllerDriver {
public:
    virtual const char *name() const = 0;
    virtual bool can_rumble() const { return true; } // asked after attach(), for the log
    virtual bool matches(const Advert &advert) const = 0;
    // Called once the link is encrypted and every characteristic is known. False if this is not the driver's device.
    virtual bool attach(Link &link, const Characteristic *chars, size_t count) = 0;
    // A notification arrived. True if `pad` changed.
    virtual bool input(uint16_t handle, const uint8_t *data, size_t size, Gamepad &pad) = 0;
    // Called every few milliseconds, for keepalives and vibration: play `rumble` as well as the controller can.
    virtual void tick(Link &link, uint32_t now_ms, const Rumble &rumble) = 0;
    // Switch the controller off.
    virtual void sleep(Link &link) = 0;
};

} // namespace puckbox
