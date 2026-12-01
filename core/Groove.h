#pragma once
// Groove for the master clock: shuffle (8th or 16th) or a "feel" taken from a real drummer.
//
// A groove moves each of the 16 sixteenths of a 4/4 bar a little earlier or later.
// The clock ticks are stretched between those points, so every device that follows
// BR41NROD's clock plays with the same feel, and so do the arpeggiators.
//
// Grooves can be taken from a MIDI file (a played drum part, or a groove template exported
// from Cubase, Nuendo or Logic as MIDI) or from an audio loop (a breakbeat WAV).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace swtd::br41nrod
{
    class Groove
    {
    public:
        // Offset of each sixteenth in a bar, in sixteenths (+0.3 = a third of a 16th late).
        std::array<float, 16> offsets {};
        float amount = 1.0f;   // 0..1, scales the offsets

        static Groove straight() { return {}; }
        // division 8 or 16, swing 50 (straight) .. 75 (hard triplet-ish shuffle)
        static Groove shuffle (int division, double swingPercent);

        bool isStraight() const noexcept;

        // Musical position (in sixteenths since the start) -> real position, and back.
        double warp (double sixteenths) const noexcept;
        double unwarp (double realSixteenths) const noexcept;

        // The same in clock ticks (6 per sixteenth).
        double warpTicks (double ticks) const noexcept   { return warp (ticks / 6.0) * 6.0; }
        double unwarpTicks (double ticks) const noexcept { return unwarp (ticks / 6.0) * 6.0; }

    private:
        std::array<double, 17> points() const noexcept;   // real positions of steps 0..16 in one bar
    };

    struct GrooveResult
    {
        bool ok = false;
        Groove groove;
        int hits = 0;              // notes or drum hits that were used
        int bars = 0;              // length of the source
        double bpm = 0.0;          // tempo of the source (audio loops: estimated)
        std::string message;       // why it failed
    };

    // MIDI file (type 0 or 1): every Note On counts. Notes far from the grid are ignored.
    GrooveResult grooveFromMidiFile (const std::vector<uint8_t>& file);

    // Hit times (seconds) of a loop that is a whole number of 4/4 bars long and starts on the beat.
    GrooveResult grooveFromHits (const std::vector<double>& hitSeconds, double loopSeconds);

    // Drum hits in a mono signal (seconds).
    std::vector<double> detectHits (const float* mono, int numSamples, double sampleRate);
}
