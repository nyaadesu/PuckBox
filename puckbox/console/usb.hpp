// The board as a wired controller on its USB port: a Pro Controller 2 in the dock, or one of the other kinds.
#pragma once
#include <cstdint>

#include "mouse.hpp"
#include "pro2_input.hpp"
#include "usb_mode.hpp"

void usb_begin(const uint8_t own_address[6], puckbox::UsbMode kind, puckbox::MouseMode mouse);
void usb_set_mode(puckbox::UsbMode);        // unplugs and plugs in again if it is a change
bool usb_can_wake();                        // only a Switch 2 can be woken
bool usb_active();                          // plugged in, set up and not suspended
bool usb_heard();                           // the host has sent something since power on

struct UsbStats {                           // what the host has done since power on, for the log
    bool mounted, suspended;
    uint32_t commands, seen, rumbles;       // `seen` has a bit set for every command number asked for
    uint32_t reports, controls;             // input reports the host has read, control requests it has made
    uint8_t last, last_sub;
};
UsbStats usb_stats();
struct MouseStats {                         // the mouse test, since it was last plugged in, for the log
    uint8_t mode;                           // 0 when there is no mouse
    uint32_t asked, moves, queued, taken;   // description read, pad moves, reports queued and reports the host took
};
MouseStats usb_mouse_stats();
struct RumbleStats {                        // vibration reports from the console, for the log
    uint32_t read, unread;                  // understood and not, since power on
    uint32_t samples;                       // built-in samples asked for, and the number of the last one
    uint8_t last_sample;
    uint16_t low, high;                     // the strongest since the last call
    uint16_t last_low, last_high;           // the last level that was not silence
    uint8_t sample[20];                     // the start of the latest one that was strong or not understood
};
RumbleStats usb_rumble_stats(bool take_peak = true); // false: leave `low` and `high` for the next caller
bool usb_sleep_told(); // true once each time the console says it is going to sleep
unsigned usb_history(uint16_t *out, unsigned max); // the first requests, command in the high byte, in order
void usb_send(const puckbox::pro2::Input &); // the latest state to report
void usb_mouse(const puckbox::MouseMove &);  // moves add up until they are sent
void usb_set_mouse(puckbox::MouseMode);      // unplugs and plugs in again if it is a change
puckbox::Rumble usb_rumble();               // what the console (or PC) wants felt now
bool usb_console_address(uint8_t out[6]);   // false until a console has paired over USB
