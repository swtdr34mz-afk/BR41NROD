#pragma once
// SWTD AUDIO · MIDI DOCTOR
// One received (or sent) MIDI message, fixed size so it can travel through a
// lock-free FIFO without allocating on the MIDI thread.

#include <array>
#include <cstdint>
#include <cstring>

namespace swtd::mididoc
{
    enum class Direction : uint8_t { in, out };

    struct MidiEvent
    {
        static constexpr int maxInlineBytes = 256;

        double   timeMs = 0.0;      // high-resolution time when the message arrived
        uint16_t port = 0;          // index into the port table
        Direction direction = Direction::in;
        bool     truncated = false; // SysEx longer than maxInlineBytes
        uint32_t size = 0;          // full message length in bytes (even if truncated)
        std::array<uint8_t, maxInlineBytes> bytes {};

        int storedSize() const noexcept { return size > (uint32_t) maxInlineBytes ? maxInlineBytes : (int) size; }

        static MidiEvent make (double timeMs, uint16_t port, const uint8_t* data, uint32_t numBytes,
                               Direction dir = Direction::in) noexcept
        {
            MidiEvent e;
            e.timeMs = timeMs;
            e.port = port;
            e.direction = dir;
            e.size = numBytes;
            e.truncated = numBytes > (uint32_t) maxInlineBytes;
            std::memcpy (e.bytes.data(), data, (size_t) e.storedSize());
            return e;
        }

        uint8_t status() const noexcept   { return size > 0 ? bytes[0] : 0; }
        bool isChannelMessage() const noexcept { return status() >= 0x80 && status() < 0xF0; }
        int channel() const noexcept      { return isChannelMessage() ? (status() & 0x0F) + 1 : 0; } // 1..16, 0 = none
    };
}
