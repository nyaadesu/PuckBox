// Counts presses of a button, so one press can be told from three.
#pragma once
#include <cstdint>

namespace puckbox {

class PressCounter {
public:
    static constexpr uint32_t BOUNCE_MS = 30, PRESS_MS = 600, GAP_MS = 400, HOLD_MS = 10000;
    static constexpr int HELD = -1;

    // Call every few milliseconds. Returns the number of short presses once no more are coming, HELD once when
    // the button has been down for HOLD_MS, and otherwise 0.
    int update(bool pressed, uint32_t now)
    {
        if (pressed != down_) {
            down_ = pressed;
            const uint32_t held = now - changed_;
            changed_ = now;
            if (!pressed && held >= BOUNCE_MS) {
                if (held < PRESS_MS)
                    count_++;
                else
                    count_ = 0; // a longer hold is not a press
            }
        }
        if (down_ && !reported_hold_ && now - changed_ >= HOLD_MS) {
            reported_hold_ = true;
            count_ = 0;
            return HELD;
        }
        if (!down_) {
            reported_hold_ = false;
            if (count_ && now - changed_ >= GAP_MS) {
                const int n = count_;
                count_ = 0;
                return n;
            }
        }
        return 0;
    }

private:
    uint32_t changed_ = 0;
    int count_ = 0;
    bool down_ = false, reported_hold_ = false;
};

} // namespace puckbox
