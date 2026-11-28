#pragma once
// Live diagnostics fed with every incoming event (on the app side, never on the MIDI thread).

#include "MidiEvent.h"

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace swtd::br41nrod
{
    // Tracks Note On without matching Note Off, per port, channel and note.
    class StuckNoteTracker
    {
    public:
        struct HeldNote { uint16_t port; int channel; int note; double sinceMs; };

        void process (const MidiEvent& e);
        std::vector<HeldNote> heldLongerThan (double nowMs, double thresholdMs) const;
        int heldCount() const;
        void clearPort (uint16_t port);
        void clearAll();

    private:
        struct Key { uint16_t port; uint8_t channel; uint8_t note; double since; };
        std::vector<Key> held; // small: only notes currently down
        void release (uint16_t port, int channel, int note);
        void releaseChannel (uint16_t port, int channel);
    };

    // Measures tempo and jitter of incoming MIDI clock (0xF8) on one port.
    class ClockAnalyzer
    {
    public:
        explicit ClockAnalyzer (size_t windowTicks = 96) : window (windowTicks) {}

        void process (const MidiEvent& e);
        bool isReceiving (double nowMs) const { return lastTickMs > 0 && nowMs - lastTickMs < 500.0; }
        double bpm() const;            // 0 when unknown
        double jitterMs() const;       // standard deviation of tick intervals
        double maxGapMs() const;       // longest interval in window
        int dropouts() const { return dropoutCount; }
        bool isRunning() const { return running; }
        void reset();

    private:
        size_t window;
        std::deque<double> intervals;
        double lastTickMs = 0.0;
        int dropoutCount = 0;
        bool running = false;
    };
}
