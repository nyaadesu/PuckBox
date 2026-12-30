// When the settings page may connect. It takes the button on the board to open, and closes again by itself.
#pragma once
#include <cstdint>

namespace puckbox {

class SettingsWindow {
public:
    static constexpr uint32_t IDLE_MS = 120000; // open this long with nothing connected
    static constexpr uint32_t MAX_MS = 600000;  // and this long at most

    void open(uint32_t now) { open_ = true, since_ = idle_since_ = now; }

    // Call every few milliseconds. True while open.
    bool tick(uint32_t now, bool connected)
    {
        if (connected)
            idle_since_ = now;
        if (open_ && (now - since_ >= MAX_MS || now - idle_since_ >= IDLE_MS))
            open_ = false;
        return open_;
    }

    bool is_open() const { return open_; }

private:
    uint32_t since_ = 0, idle_since_ = 0;
    bool open_ = false;
};

} // namespace puckbox
