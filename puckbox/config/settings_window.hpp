// When the settings page may connect. It takes the button on the board to open, and the button closes it again.
// It stays open through restarts until then. Time can close it too, but no limit is set for now.
#pragma once
#include <cstdint>

namespace puckbox {

class SettingsWindow {
public:
    // 0 is no limit. The limits used before: 120000, 600000 and 3600000.
    static constexpr uint32_t IDLE_MS = 0;      // open this long with nothing connected
    static constexpr uint32_t MAX_MS = 0;       // and this long at most
    static constexpr uint32_t DEBUG_MAX_MS = 0; // or this long while someone is debugging

    void open(uint32_t now) { open_ = true, since_ = idle_since_ = now; }
    void close() { open_ = false; }

    // Call every few milliseconds. True while open.
    bool tick(uint32_t now, bool connected, bool debugging = false)
    {
        if (connected)
            idle_since_ = now;
        const uint32_t most = debugging ? DEBUG_MAX_MS : MAX_MS;
        if (open_ && ((most && now - since_ >= most) || (IDLE_MS && now - idle_since_ >= IDLE_MS)))
            open_ = false;
        return open_;
    }

    bool is_open() const { return open_; }

private:
    uint32_t since_ = 0, idle_since_ = 0;
    bool open_ = false;
};

} // namespace puckbox
