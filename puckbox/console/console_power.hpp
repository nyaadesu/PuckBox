// When to wake the console and when to switch the controller off. This works the same for every controller.
//
//  - The console goes to sleep: the controller is switched off.
//  - A controller connects while the console sleeps: the console is woken.
//
// The dock cuts the board's power for a moment when the console sleeps, so the board starts over and a
// controller that was on connects again by itself. That must not wake the console. The board therefore remembers
// that a controller was connected, and switches that first reconnection off instead.
#pragma once
#include <cstdint>

namespace puckbox {

class ConsolePower {
public:
    // With the console awake, USB was ready within 0.7 s in every start logged in the dock. A host that has said
    // nothing by QUIET is taken to be asleep; one that has started talking gets longer to finish.
    static constexpr uint32_t USB_QUIET_MS = 1500, USB_BOOT_MS = 5000;
    static constexpr uint32_t USB_LOST_MS = 2000;  // shorter gaps are not sleep
    static constexpr uint32_t LEFTOVER_MS = 45000; // how long after power on a reconnection counts as a leftover
    static constexpr uint32_t WAKE_MS = 20000;     // how long to send the wake signal
    static constexpr uint32_t OFF_RETRY_MS = 1000;
    static constexpr int OFF_TRIES = 5;

    enum class State { Starting, Awake, Asleep };

    struct Actions {
        bool sleep_controller = false, start_wake = false, stop_wake = false;
    };

    // `was_connected`: what remember() said when the board last lost power.
    ConsolePower(bool was_connected, uint32_t now_ms)
        : boot_(now_ms), leftover_(was_connected), remember_(was_connected) {}

    // Call every few milliseconds. `usb_heard`: the host has sent something since power on. `home` is the
    // controller's Home button.
    Actions tick(uint32_t now, bool usb_active, bool usb_heard, bool connected, bool home)
    {
        Actions out;
        const bool new_connection = connected && !connected_;
        const bool new_home = home && !home_;
        if (!connected && connected_)
            remember_ = false;
        if (new_connection)
            remember_ = true, fresh_ = true, tries_left_ = 0;
        connected_ = connected;
        home_ = home;
        if (leftover_ && now - boot_ >= LEFTOVER_MS && !connected)
            leftover_ = false, remember_ = false;

        if (usb_active) {
            out.stop_wake = waking_;
            waking_ = false;
            state_ = State::Awake;
            remember_ = connected;
            lost_ = leftover_ = false;
            fresh_ = false;
            tries_left_ = 0;
            return out;
        }

        if (state_ == State::Awake) {
            if (!lost_)
                lost_ = true, lost_at_ = now;
            else if (now - lost_at_ >= USB_LOST_MS) {
                state_ = State::Asleep;
                fresh_ = false; // it was in use: switch it off, do not wake
                if (connected)
                    tries_left_ = OFF_TRIES, off_at_ = now - OFF_RETRY_MS;
            }
        } else if (state_ == State::Starting && now - boot_ >= (usb_heard ? USB_BOOT_MS : USB_QUIET_MS)) {
            state_ = State::Asleep;
        }

        if (state_ == State::Asleep) {
            bool wake = new_home;
            if (fresh_ && connected) {
                fresh_ = false;
                if (leftover_ && now - boot_ < LEFTOVER_MS)
                    leftover_ = false, tries_left_ = OFF_TRIES, off_at_ = now - OFF_RETRY_MS;
                else
                    wake = true;
            }
            if (tries_left_ && connected && now - off_at_ >= OFF_RETRY_MS) {
                out.sleep_controller = true;
                off_at_ = now;
                tries_left_--;
            }
            if (wake && !waking_) {
                out.start_wake = waking_ = true;
                wake_at_ = now;
                tries_left_ = 0;
            }
            if (waking_ && now - wake_at_ >= WAKE_MS) {
                waking_ = false;
                out.stop_wake = true;
            }
        }
        return out;
    }

    bool remember() const { return remember_; } // keep this in flash
    State state() const { return state_; }
    bool waking() const { return waking_; }

private:
    uint32_t boot_, lost_at_ = 0, off_at_ = 0, wake_at_ = 0;
    int tries_left_ = 0;
    State state_ = State::Starting;
    bool leftover_, remember_, connected_ = false, home_ = false, fresh_ = false, lost_ = false, waking_ = false;
};

} // namespace puckbox
