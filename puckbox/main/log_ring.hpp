// Which slot of the log's ring holds which line. Lines are numbered so that a reader can follow the log while it
// is being written, and notices when the oldest lines have been written over.
#pragma once
#include <cstdint>

namespace puckbox {

struct LogRing {
    uint32_t slots = 0;
    uint32_t head = 0; // the number of the next line to be written

    // `first` is the slot the next line goes into.
    void start(uint32_t count, uint32_t first) { slots = count, head = count + first; }
    uint32_t slot(uint32_t line) const { return line % slots; }
    uint32_t oldest() const { return head - slots; }

    // Moves `line` forward if it is gone. False when there is nothing more to read.
    bool readable(uint32_t &line) const
    {
        if (head - line > slots)
            line = oldest();
        return line != head;
    }
};

} // namespace puckbox
