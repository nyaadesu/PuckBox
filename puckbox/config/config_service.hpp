// The settings page's side of the board: a Bluetooth service a phone or computer connects to, and the saved
// copy of the settings.
#pragma once
#include <cstdint>

#include "mouse.hpp"
#include "settings.hpp"
#include "usb_mode.hpp"

// `settings` is loaded from flash and kept up to date. Call before the radio starts.
void config_begin(puckbox::Settings &settings);
void config_register(); // adds the service; radio_begin() calls it at the right moment
void config_toggle();   // accept a connection for a while, or stop and disconnect
void config_reset();    // back to the defaults
puckbox::MouseMode config_mouse();     // the mouse test, off unless the page turned it on
puckbox::UsbMode config_usb_mode();    // which controller to be over USB, a Pro Controller 2 unless the page says
// Call every few milliseconds. `radio_busy`: the wake signal is being sent, so stay off the air. The controller
// comes first: while one is `controller_coming` no page is invited, and while it is `controller_blocked` a connected
// page is dropped (it connects again by itself).
void config_tick(uint32_t now_ms, bool radio_busy, bool controller_coming, bool controller_blocked);
bool config_blinking(); // for two minutes after the button opened settings
bool config_debugging();               // the page wants the log and live numbers
void config_status(const char *fields); // the live numbers, tab between them; only kept while debugging
