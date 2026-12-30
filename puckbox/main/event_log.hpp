// A short log in flash of what happened (starts, sleeps, connections, wakes), readable after the fact with
// esptool or from the settings page. The USB port is busy being a controller, so there is no serial monitor.
#pragma once
#include <cstdint>

constexpr unsigned LOG_LINE = 128; // bytes, including the end

void log_init();
void log_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Reading it back, oldest first: start at log_oldest() and call log_read() until it is false. Later calls give
// the lines written since.
uint32_t log_oldest();
bool log_read(uint32_t &line, char (&out)[LOG_LINE]);
