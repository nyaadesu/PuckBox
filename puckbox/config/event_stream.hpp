// What the board tells the page goes out as lines of text, cut to whatever fits in one Bluetooth packet. The
// first letter of a line says what it is (web/app.js reads the same ones):
//   X  settings are closing; "button" or "time"
//   R  the settings were changed on the board: read them again
//   K  the paired controllers, or which is connected, changed: read them again
//   V  the version of the firmware that is running
//   I  the update is installed and the board is restarting
//   E  why an update failed
//   C  about the last crash     (debug)
//   S  live numbers, tab between them (debug)
//   L  a line of the log        (debug)
#pragma once
#include <cstddef>
#include <cstdio>

namespace puckbox {

class LineOut {
public:
    static constexpr size_t MAX = 256;

    bool empty() const { return sent_ == size_; }
    void clear() { sent_ = size_ = 0; }

    void set(char kind, const char *text)
    {
        const int n = std::snprintf(line_, sizeof line_ - 1, "%c%s", kind, text);
        size_ = n < 0 ? 0 : static_cast<size_t>(n) < sizeof line_ - 2 ? n : sizeof line_ - 2;
        line_[size_++] = '\n';
        sent_ = 0;
    }

    // The next piece, of at most `room` bytes. It stays the next until taken() says it went out.
    const char *piece(size_t room, size_t &size) const
    {
        size = size_ - sent_ < room ? size_ - sent_ : room;
        return line_ + sent_;
    }
    void taken(size_t size) { sent_ += size; }

private:
    char line_[MAX];
    size_t size_ = 0, sent_ = 0;
};

// The time between the controller's reports, since the last reset().
struct ReportGaps {
    uint32_t count = 0, gaps = 0, total_us = 0, max_us = 0;
    int64_t last_us = 0;

    void seen(int64_t now_us)
    {
        count++;
        if (last_us && now_us - last_us < 1000000) { // longer is a disconnect, not a gap
            const uint32_t gap = static_cast<uint32_t>(now_us - last_us);
            gaps++;
            total_us += gap;
            if (gap > max_us)
                max_us = gap;
        }
        last_us = now_us;
    }
    void reset() { count = gaps = total_us = max_us = 0; }
};

} // namespace puckbox
