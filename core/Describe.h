#pragma once
// Turns raw MIDI bytes into plain language: "Note On · C3 vel 100", "CC 74 = 64 · Brightness".

#include <cstdint>
#include <string>

namespace swtd::br41nrod
{
    enum class MsgType : uint8_t
    {
        noteOff, noteOn, polyAftertouch, controlChange, programChange, channelPressure, pitchBend,
        sysEx, mtcQuarterFrame, songPosition, songSelect, tuneRequest,
        clock, start, continue_, stop, activeSensing, reset, unknown
    };

    // Groups used by the monitor's filter buttons.
    enum class Category : uint8_t { notes, controllers, program, pitchBend, aftertouch, sysEx, clock, transport, activeSensing, other, count };

    struct Description
    {
        MsgType type = MsgType::unknown;
        Category category = Category::other;
        int channel = 0;          // 1..16, 0 = not a channel message
        std::string typeName;     // "Note On"
        std::string data;         // "C3  vel 100"
        std::string meaning;      // "Middle C" / "Brightness"
    };

    struct DescribeOptions
    {
        int middleCOctave = 3;    // C3 = note 60 (Yamaha/Ableton/JUCE). Some devices say C4.
        int pitchBendRangeSemitones = 2;
    };

    Description describe (const uint8_t* bytes, int numBytes, const DescribeOptions& opts = {});

    std::string noteName (int noteNumber, int middleCOctave = 3);
    const char* controllerName (int cc);           // "" when the number has no standard meaning
    std::string manufacturerName (const uint8_t* sysex, int numBytes); // "" when unknown
    std::string toHex (const uint8_t* bytes, int numBytes, int maxBytes = 48);
    // For a MIDI Identity Reply: who made the device ("" when it is no identity reply).
    std::string identityReplyMaker (const uint8_t* bytes, int numBytes);
    const char* categoryName (Category c);

    // SysEx sanity check used by diagnostics. Empty string = looks fine.
    std::string checkSysEx (const uint8_t* bytes, int numBytes, bool truncatedCopy);
}
