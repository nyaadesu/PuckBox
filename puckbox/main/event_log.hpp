// A short log in flash of what happened (starts, sleeps, connections, wakes), readable after the fact with
// esptool. The USB port is busy being a controller, so there is no serial monitor.
#pragma once

void log_init();
void log_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
