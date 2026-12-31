// Finds, pairs and holds one Bluetooth controller of any supported kind.
#pragma once
#include <cstdint>

#include "controller.hpp"
#include "gamepad.hpp"

// `on_pad` is called from the Bluetooth task for every report, and once with an empty state on disconnect.
// Call once the radio is up.
void ble_begin(puckbox::ControllerDriver *const *drivers, int count, void (*on_pad)(const puckbox::Gamepad &));
void ble_tick(uint32_t now_ms, puckbox::Rumble rumble);
bool ble_linked();             // a controller has connected and proved itself; it may still be being set up
bool ble_connected();          // a controller is connected and set up
bool ble_coming();             // one is on its way in: keep other connections from starting
bool ble_blocked();            // the radio refused to connect to it: other connections have to go
bool ble_pairing_open();       // new controllers are accepted
void ble_open_pairing();       // accept a new controller for two minutes
void ble_forget_controllers(); // drop every pairing with controllers

struct PairedController {
    uint8_t id[6]; // identity address
    bool connected;
};
int ble_paired(PairedController *out, int max);           // how many were filled in
bool ble_current(uint8_t id[6], const char **name);       // the connected controller and its kind
void ble_unpair(const uint8_t id[6]);                     // switch it off if connected, and drop the pairing
uint32_t ble_write_failures(); // writes to the controller that the radio did not take
void ble_sleep_controller();
float ble_interval_ms();       // how often the link runs, 0 with no controller
