#include "Clock.h"

#include <cmath>

namespace swtd::br41nrod
{
    static double clampBpm (double b) { return b < 20.0 ? 20.0 : (b > 300.0 ? 300.0 : b); }

    void ClockTimeline::start (double nowMs, double bpm)
    {
        tempo = clampBpm (bpm);
        origin = nowMs;
        baseTick = 0;
    }

    void ClockTimeline::setBpm (double bpm, double nowMs)
    {
        const int64_t next = tickAt (nowMs) + 1;
        const double nextTime = tickTime (next);
        tempo = clampBpm (bpm);
        origin = nextTime;
        baseTick = next;
    }

    int64_t ClockTimeline::tickAt (double nowMs) const noexcept
    {
        const double rel = (nowMs - origin) / periodMs();
        return baseTick + (int64_t) std::floor (rel + 1e-9);
    }

    double TapTempo::tap (double nowMs)
    {
        if (! taps.empty() && nowMs - taps.back() > 2000.0) taps.clear();
        taps.push_back (nowMs);
        while (taps.size() > 5) taps.pop_front();
        if (taps.size() < 2) return 0.0;
        const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
        if (avg <= 0.0) return 0.0;
        return clampBpm (60000.0 / avg);
    }

    BarBeat barBeatFromTicks (int64_t ticks, int beatsPerBar)
    {
        if (ticks < 0) ticks = 0;
        const int64_t beats = ticks / ClockTimeline::ppqn;
        return { beats / beatsPerBar + 1, (int) (beats % beatsPerBar) + 1 };
    }
}
