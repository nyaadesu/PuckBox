// Finds, pairs and holds one Bluetooth controller of any supported kind.
#pragma once
#include <cstdint>

#include "controller.hpp"
#include "gamepad.hpp"

// `on_pad` is called from the Bluetooth task for every report, and once with an empty state on disconnect.
// Call once the radio is up.
void ble_begin(puckbox::ControllerDriver *const *drivers, int count, void (*on_pad)(const puckbox::Gamepad &));
void ble_tick(uint32_t now_ms, puckbox::Rumble rumble);
bool ble_connected();          // a controller is connected and set up
bool ble_pairing_open();       // new controllers are accepted
void ble_open_pairing();       // accept a new controller for two minutes
void ble_forget_controllers(); // drop every pairing with controllers
void ble_sleep_controller();
float ble_interval_ms();       // how often the link runs, 0 with no controller
