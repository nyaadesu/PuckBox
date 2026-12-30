// New firmware arriving over Bluetooth. It goes into the slot that is not running, and is only started if its
// signature is good. If it then does not get going, the bootloader goes back to the old one.
#pragma once
#include <cstddef>
#include <cstdint>

constexpr size_t UPDATE_SIGNATURE = 64; // ECDSA P-256 over the SHA-256 of the image, r then s

// Each returns null, or why it failed; a failure ends the update.
const char *update_begin(uint32_t size, const uint8_t (&signature)[UPDATE_SIGNATURE]);
const char *update_data(const uint8_t *data, size_t size);
const char *update_finish(); // checks it all; on success the next restart runs the new firmware
void update_abort();
bool update_running();
