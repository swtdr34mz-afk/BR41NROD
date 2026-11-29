#pragma once
// Where real-time code sends its MIDI: a plain function pointer, no allocation, no std::function.

#include <cstdint>

namespace swtd::br41nrod
{
    struct MidiSink
    {
        void (*send) (void* context, int dstPort, const uint8_t* bytes, int size) = nullptr;
        void* context = nullptr;

        void operator() (int dst, const uint8_t* b, int n) const noexcept { if (send != nullptr) send (context, dst, b, n); }
    };
}
