#include "Analyzers.h"

#include <algorithm>
#include <cmath>

namespace swtd::br41nrod
{
    // ---------------- StuckNoteTracker ----------------

    void StuckNoteTracker::release (uint16_t port, int channel, int note)
    {
        held.erase (std::remove_if (held.begin(), held.end(), [&] (const Key& k)
                    { return k.port == port && k.channel == channel && k.note == note; }),
                    held.end());
    }

    void StuckNoteTracker::releaseChannel (uint16_t port, int channel)
    {
        held.erase (std::remove_if (held.begin(), held.end(), [&] (const Key& k)
                    { return k.port == port && k.channel == channel; }),
                    held.end());
    }

    void StuckNoteTracker::process (const MidiEvent& e)
    {
        if (e.size < 3 || ! e.isChannelMessage())
            return;

        const int type = e.status() & 0xF0;
        const int ch = e.channel();
        const int note = e.bytes[1], value = e.bytes[2];

        if (type == 0x90 && value > 0)
        {
            release (e.port, ch, note); // retrigger: keep one entry, newest time
            held.push_back ({ e.port, (uint8_t) ch, (uint8_t) note, e.timeMs });
        }
        else if (type == 0x80 || (type == 0x90 && value == 0))
        {
            release (e.port, ch, note);
        }
        else if (type == 0xB0 && (note == 120 || note == 123))
        {
            releaseChannel (e.port, ch); // All Sound Off / All Notes Off
        }
    }

    std::vector<StuckNoteTracker::HeldNote> StuckNoteTracker::heldLongerThan (double nowMs, double thresholdMs) const
    {
        std::vector<HeldNote> out;
        for (const auto& k : held)
            if (nowMs - k.since >= thresholdMs)
                out.push_back ({ k.port, k.channel, k.note, k.since });
        return out;
    }

    int StuckNoteTracker::heldCount() const { return (int) held.size(); }

    void StuckNoteTracker::clearPort (uint16_t port)
    {
        held.erase (std::remove_if (held.begin(), held.end(), [&] (const Key& k) { return k.port == port; }), held.end());
    }

    void StuckNoteTracker::clearAll() { held.clear(); }

    // ---------------- ClockAnalyzer ----------------

    void ClockAnalyzer::process (const MidiEvent& e)
    {
        if (e.size < 1) return;
        switch (e.status())
        {
            case 0xFA: running = true; intervals.clear(); lastTickMs = 0.0; return; // Start
            case 0xFB: running = true; return;                                   // Continue
            case 0xFC: running = false; return;                                  // Stop
            case 0xF8: break;
            default: return;
        }

        if (lastTickMs > 0.0)
        {
            const double dt = e.timeMs - lastTickMs;
            if (dt > 0.0 && dt < 1000.0)
            {
                // A gap of more than twice the current average counts as a dropout.
                if (intervals.size() >= 24)
                {
                    double avg = 0; for (double v : intervals) avg += v; avg /= (double) intervals.size();
                    if (dt > avg * 2.0) { ++dropoutCount; }
                }
                intervals.push_back (dt);
                while (intervals.size() > window) intervals.pop_front();
            }
            else if (dt >= 1000.0)
            {
                intervals.clear(); // clock paused, start measuring again
            }
        }
        lastTickMs = e.timeMs;
    }

    double ClockAnalyzer::bpm() const
    {
        if (intervals.size() < 12) return 0.0;
        double sum = 0; for (double v : intervals) sum += v;
        const double avg = sum / (double) intervals.size();
        return avg > 0 ? 60000.0 / (avg * 24.0) : 0.0;
    }

    double ClockAnalyzer::jitterMs() const
    {
        if (intervals.size() < 12) return 0.0;
        double sum = 0; for (double v : intervals) sum += v;
        const double avg = sum / (double) intervals.size();
        double var = 0; for (double v : intervals) var += (v - avg) * (v - avg);
        return std::sqrt (var / (double) intervals.size());
    }

    double ClockAnalyzer::maxGapMs() const
    {
        double m = 0; for (double v : intervals) m = std::max (m, v);
        return m;
    }

    void ClockAnalyzer::reset()
    {
        intervals.clear(); lastTickMs = 0.0; dropoutCount = 0; running = false;
    }
}
