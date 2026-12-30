// Starts the Bluetooth stack, which the controller layer and the wake signal both use.
#pragma once
#include <cstdint>

void radio_begin(); // returns once it is ready
void radio_address(uint8_t out[6]);
