#pragma once
// Fixed-capacity history of events for the monitor. Oldest entries fall out first.

#include "MidiEvent.h"

#include <cstdint>
#include <vector>

namespace swtd::br41nrod
{
    class EventLog
    {
    public:
        explicit EventLog (size_t capacity) : buffer (capacity) {}

        void add (const MidiEvent& e)
        {
            buffer[head] = e;
            head = (head + 1) % buffer.size();
            if (count < buffer.size()) ++count;
            ++total;
        }

        // 0 = oldest kept entry, size()-1 = newest
        const MidiEvent& at (size_t index) const
        {
            const size_t start = (head + buffer.size() - count) % buffer.size();
            return buffer[(start + index) % buffer.size()];
        }

        size_t size() const noexcept       { return count; }
        size_t capacity() const noexcept   { return buffer.size(); }
        uint64_t totalAdded() const noexcept { return total; }
        void clear() noexcept              { head = 0; count = 0; }

    private:
        std::vector<MidiEvent> buffer;
        size_t head = 0, count = 0;
        uint64_t total = 0;
    };
}
