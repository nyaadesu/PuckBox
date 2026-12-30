// Sends the console's Bluetooth wake signal.
#pragma once
#include <cstdint>

void wake_start(const uint8_t console[6]);
void wake_stop();
