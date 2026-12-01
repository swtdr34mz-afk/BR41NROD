#pragma once
// Master clock timing: 24 ticks per quarter note, tempo changes keep the phase,
// per-device offsets (a device that sounds late gets its clock earlier).

#include <cstdint>
#include <deque>

namespace swtd::br41nrod
{
    class ClockTimeline
    {
    public:
        static constexpr int ppqn = 24;

        void start (double nowMs, double bpm);                // first tick at nowMs
        void setBpm (double bpm, double nowMs);               // keeps the beat grid continuous
        void nudge (double ms) { origin += ms; }              // shift phase, e.g. to line up with a drummer

        double bpm() const noexcept      { return tempo; }
        double periodMs() const noexcept { return 60000.0 / (tempo * ppqn); }
        double tickTime (int64_t tick) const noexcept { return origin + (double) (tick - baseTick) * periodMs(); }
        double timeAtTick (double tick) const noexcept { return origin + (tick - (double) baseTick) * periodMs(); }
        int64_t tickAt (double nowMs) const noexcept;         // last tick at or before nowMs (-1 before start)
        double tickPosition (double nowMs) const noexcept     // fractional ticks, for the arpeggiators
        { return (double) baseTick + (nowMs - origin) / periodMs(); }

    private:
        double tempo = 120.0;
        double origin = 0.0;
        int64_t baseTick = 0;
    };

    // Averages the last few taps. Taps more than 2 s apart start over.
    class TapTempo
    {
    public:
        double tap (double nowMs);   // returns the new tempo, or 0 while there are too few taps
        void reset() { taps.clear(); }

    private:
        std::deque<double> taps;
    };

    // Beat/bar display from a running tick count (4/4).
    struct BarBeat { int64_t bar = 1; int beat = 1; };
    BarBeat barBeatFromTicks (int64_t ticksSinceStart, int beatsPerBar = 4);
}
