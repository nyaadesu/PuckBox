// The board as a wired Pro Controller 2 on the dock's USB port.
#pragma once
#include <cstdint>

#include "pro2_input.hpp"

void usb_begin(const uint8_t own_address[6]);
bool usb_active();                          // plugged in, set up and not suspended
bool usb_heard();                           // the host has sent something since power on
void usb_send(const puckbox::pro2::Input &); // the latest state to report
puckbox::Rumble usb_rumble();               // what the console wants felt now
bool usb_console_address(uint8_t out[6]);   // false until a console has paired over USB
