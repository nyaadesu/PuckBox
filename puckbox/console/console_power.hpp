// When to wake the console and when to switch the controller off. This works the same for every controller.
//
//  - The console goes to sleep: the controller is switched off, at once if the console says so over USB.
//  - A controller connects while the console sleeps: the console is woken.
//
// The dock cuts the board's power for a moment when the console sleeps, so the board starts over and a
// controller that was on connects again by itself. That must not wake the console. The board therefore remembers
// that a controller was connected, and switches that first reconnection off instead.
//
// A docked console says it is going to sleep, then cuts the power, powers the port again for a few seconds, says it
// once more and cuts again. So the board also remembers that it was told: a controller switched on by hand in that
// time is left alone, and wakes the console once the console is down.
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
    static constexpr uint32_t SLEEP_MS = 20000;    // USB still up this long after being told: it did not sleep

    enum class State { Starting, Awake, Asleep };

    struct Actions {
        bool sleep_controller = false, start_wake = false, stop_wake = false;
    };

    // `was_connected` and `was_told`: what remember() and told_to_sleep() said when the board last lost power.
    ConsolePower(bool was_connected, uint32_t now_ms, bool was_told = false)
        : boot_(now_ms), told_at_(now_ms), leftover_(was_connected), remember_(was_connected), told_(was_told) {}

    // Call every few milliseconds. `usb_heard`: the host has sent something since power on. `home` is the
    // controller's Home button. `sleep_told`: the console has just said it is going to sleep. `connected` means set
    // up and able to take commands; `linked` is true earlier, as soon as the controller has proved itself.
    Actions tick(uint32_t now, bool usb_active, bool usb_heard, bool connected, bool home, bool sleep_told = false,
                 bool linked = false)
    {
        Actions out;
        const bool new_connection = connected && !connected_;
        const bool new_home = home && !home_;
        if (linked && !linked_)
            early_ = true;
        if (!linked)
            early_ = false;
        linked_ = linked;
        if (!connected && connected_)
            remember_ = false;
        if (new_connection) {
            remember_ = fresh_ = true;
            tries_left_ = 0;
            by_hand_ = false;
            if (told_) {
                // Either it was on all along and did not get the off command in time, or someone switched it on.
                if (leftover_ && now - boot_ < LEFTOVER_MS)
                    switch_off(now), fresh_ = false;
                else
                    by_hand_ = true, remember_ = false;
                leftover_ = false;
            }
        }
        connected_ = connected;
        home_ = home;
        if (leftover_ && now - boot_ >= LEFTOVER_MS && !connected)
            leftover_ = false, remember_ = false;

        // Only the first time counts: after the restart it is said again, maybe to a controller switched on since.
        if (sleep_told && !told_) {
            told_ = true;
            told_at_ = now;
            by_hand_ = fresh_ = leftover_ = false;
            if (connected)
                switch_off(now);
        }
        if (told_ && usb_active && now - told_at_ >= SLEEP_MS) {
            told_ = by_hand_ = false;
            tries_left_ = 0;
        }

        if (usb_active) {
            out.stop_wake = waking_;
            waking_ = false;
            state_ = State::Awake;
            lost_ = false;
            if (!told_) {
                remember_ = connected;
                leftover_ = fresh_ = false;
                tries_left_ = 0;
            }
            send_off(now, connected, out);
            return out;
        }

        if (state_ == State::Awake) {
            if (!lost_)
                lost_ = true, lost_at_ = now;
            else if (now - lost_at_ >= USB_LOST_MS) {
                state_ = State::Asleep;
                fresh_ = by_hand_; // it was in use: switch it off, do not wake
                if (connected && !by_hand_)
                    switch_off(now);
            }
        } else if (state_ == State::Starting && now - boot_ >= (usb_heard ? USB_BOOT_MS : USB_QUIET_MS)) {
            state_ = State::Asleep;
        }

        if (state_ == State::Asleep) {
            told_ = by_hand_ = false; // the console is down: from here a controller switched on wakes it
            bool wake = new_home;
            // Wake without waiting for the setup, unless this is the controller that was on before the power cut.
            // Nothing else is decided yet: if it drops out again, nothing has been forgotten.
            if (early_) {
                early_ = false;
                wake = wake || !(leftover_ && now - boot_ < LEFTOVER_MS);
            }
            if (fresh_ && connected) {
                fresh_ = false;
                if (leftover_ && now - boot_ < LEFTOVER_MS)
                    leftover_ = false, switch_off(now);
                else
                    wake = true;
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
        send_off(now, connected, out);
        return out;
    }

    bool remember() const { return remember_; } // keep this in flash
    bool told_to_sleep() const { return told_; } // and this
    State state() const { return state_; }
    bool waking() const { return waking_; }

private:
    void switch_off(uint32_t now) { tries_left_ = OFF_TRIES, off_at_ = now - OFF_RETRY_MS; }
    void send_off(uint32_t now, bool connected, Actions &out)
    {
        if (tries_left_ && connected && now - off_at_ >= OFF_RETRY_MS) {
            out.sleep_controller = true;
            off_at_ = now;
            tries_left_--;
        }
    }

    uint32_t boot_, told_at_, lost_at_ = 0, off_at_ = 0, wake_at_ = 0;
    int tries_left_ = 0;
    State state_ = State::Starting;
    bool linked_ = false, early_ = false; // `early_`: linked, and not yet looked at while asleep
    bool leftover_, remember_, told_, by_hand_ = false, connected_ = false, home_ = false, fresh_ = false, lost_ = false, waking_ = false;
};

} // namespace puckbox
