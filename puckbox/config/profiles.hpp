// Which settings are in force and which the settings page is looking at. Each paired controller has its own. One
// that has never been changed uses the shared settings, which are also what was saved before there were
// per-controller ones.
#pragma once
#include <array>
#include <cstdint>
#include <optional>

#include "settings.hpp"

namespace puckbox {

using ControllerId = std::array<uint8_t, 6>; // its Bluetooth identity address
using Owner = std::optional<ControllerId>;   // none: the shared settings

struct SettingsStore {
    virtual bool load(const Owner &owner, Settings &out) = 0; // false if nothing is saved, or not understood
    virtual void save(const Owner &owner, const Settings &s) = 0;
    virtual void erase(const ControllerId &id) = 0;
    virtual void erase_all() = 0;
};

class Profiles {
public:
    // `live` is what the translation layer reads: always the connected controller's settings.
    Profiles(Settings &live, SettingsStore &store) : live_(live), store_(store) {}

    void begin() { load({}, live_); }

    void connected(const Owner &id)
    {
        if (id == current_)
            return;
        flush();
        if (chosen_ && chosen_ == current_)
            other_ = live_; // the page stays on it
        current_ = id;
        load(current_, live_);
    }

    // The page picks whose settings it shows. None: whatever is connected.
    void choose(const Owner &id)
    {
        flush();
        chosen_ = id;
        if (!is_live())
            load(chosen_, other_);
    }

    const Settings &shown() const { return is_live() ? live_ : other_; }

    // Takes effect at once; flush() writes it to flash.
    void change(const Settings &s)
    {
        (is_live() ? live_ : other_) = s;
        unsaved_ = s;
        unsaved_owner_ = chosen_ ? chosen_ : current_;
    }

    void flush()
    {
        if (unsaved_)
            store_.save(unsaved_owner_, *unsaved_);
        unsaved_.reset();
    }

    void forget(const ControllerId &id)
    {
        if (unsaved_owner_ == id)
            unsaved_.reset();
        store_.erase(id);
        if (chosen_ == id)
            chosen_.reset();
    }

    void reset_all()
    {
        unsaved_.reset();
        store_.erase_all();
        live_ = other_ = Settings{};
    }

private:
    bool is_live() const { return !chosen_ || chosen_ == current_; }
    void load(const Owner &owner, Settings &out)
    {
        Settings s;
        if (!(owner && store_.load(owner, s))) {
            s = Settings{};
            store_.load({}, s);
        }
        out = s;
    }

    Settings &live_;
    SettingsStore &store_;
    Settings other_;
    Owner current_, chosen_, unsaved_owner_;
    std::optional<Settings> unsaved_;
};

} // namespace puckbox
