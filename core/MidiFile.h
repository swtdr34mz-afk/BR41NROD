#pragma once
// Standard MIDI File (type 1) writer for the show recorder.
// Times are milliseconds on the app clock; tempo changes during a take are kept,
// so the file lines up with the bars in any DAW.

#include <cstdint>
#include <string>
#include <vector>

namespace swtd::br41nrod
{
    struct TempoPoint { double timeMs = 0.0; double bpm = 120.0; };

    struct RecordedEvent
    {
        double timeMs = 0.0;
        uint8_t size = 0;          // 1..3, channel messages only
        uint8_t bytes[3] {};
    };

    struct RecordedTrack
    {
        std::string name;
        std::vector<RecordedEvent> events;   // time-sorted
    };

    // Milliseconds after `startMs` -> ticks, following the tempo map (first point applies from startMs).
    double msToTicks (double timeMs, double startMs, const std::vector<TempoPoint>& tempo, int ppq);

    // Writes the whole file. Notes still held at the end get a Note Off at `endMs`.
    std::vector<uint8_t> writeMidiFile (const std::string& title,
                                        const std::vector<RecordedTrack>& tracks,
                                        const std::vector<TempoPoint>& tempo,
                                        double startMs, double endMs, int ppq = 480);
}
