#include "Groove.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace swtd::br41nrod
{
    // ---- Groove -------------------------------------------------------------------------

    Groove Groove::shuffle (int division, double swing)
    {
        Groove g;
        const double s = std::clamp (swing, 50.0, 75.0) / 100.0;
        for (int i = 0; i < 16; ++i)
        {
            if (division == 8)
            {
                // the off-beat 8th moves to s of the quarter, the 16ths in between follow
                const int p = i % 4;
                if (p == 2) g.offsets[(size_t) i] = (float) (4.0 * s - 2.0);
                else if (p == 1 || p == 3) g.offsets[(size_t) i] = (float) (2.0 * s - 1.0);
            }
            else if (i % 2 == 1)
            {
                g.offsets[(size_t) i] = (float) (2.0 * s - 1.0);   // the off-beat 16th moves to s of the 8th
            }
        }
        return g;
    }

    bool Groove::isStraight() const noexcept
    {
        if (amount <= 0.0f) return true;
        for (auto o : offsets) if (std::abs (o) > 1e-4f) return false;
        return true;
    }

    std::array<double, 17> Groove::points() const noexcept
    {
        std::array<double, 17> p {};
        const double a = std::clamp ((double) amount, 0.0, 1.0);
        for (int i = 0; i < 16; ++i)
            p[(size_t) i] = i + std::clamp ((double) offsets[(size_t) i], -1.5, 1.5) * a;
        p[16] = 16.0 + p[0];
        // keep the order of the steps (at least a tenth of a sixteenth apart)
        for (int i = 1; i < 16; ++i) p[(size_t) i] = std::max (p[(size_t) i], p[(size_t) i - 1] + 0.1);
        for (int i = 15; i >= 1; --i) p[(size_t) i] = std::min (p[(size_t) i], p[(size_t) i + 1] - 0.1);
        return p;
    }

    double Groove::warp (double x) const noexcept
    {
        if (isStraight()) return x;
        const auto p = points();
        const double bar = std::floor (x / 16.0);
        const double r = x - bar * 16.0;
        const int i = std::clamp ((int) std::floor (r), 0, 15);
        const double f = r - i;
        return bar * 16.0 + p[(size_t) i] + f * (p[(size_t) i + 1] - p[(size_t) i]);
    }

    double Groove::unwarp (double y) const noexcept
    {
        if (isStraight()) return y;
        const auto p = points();
        const double bar = std::floor ((y - p[0]) / 16.0);
        const double r = y - bar * 16.0;   // now in [p0, p0 + 16)
        int i = 0;
        while (i < 15 && r >= p[(size_t) i + 1]) ++i;
        const double span = p[(size_t) i + 1] - p[(size_t) i];
        return bar * 16.0 + i + (span > 0 ? (r - p[(size_t) i]) / span : 0.0);
    }

    // ---- Taking the feel from played notes -----------------------------------------------------

    namespace
    {
        GrooveResult fromPositions (const std::vector<double>& sixteenths, int bars, double bpm)
        {
            GrooveResult res;
            res.bars = bars;
            res.bpm = bpm;
            std::array<double, 16> sum {};
            std::array<int, 16> count {};
            for (double pos : sixteenths)
            {
                const double k = std::round (pos);
                const double dev = pos - k;
                if (std::abs (dev) > 0.45) continue;   // between two steps: not a groove note
                const int step = (int) (((long long) k % 16 + 16) % 16);
                sum[(size_t) step] += dev;
                ++count[(size_t) step];
                ++res.hits;
            }
            if (res.hits < 4) { res.message = "Too few notes or hits to read a groove from"; return res; }

            // Steps nobody played follow the same step of the other half-bar / beat, else stay straight.
            std::array<double, 16> off {};
            for (int i = 0; i < 16; ++i) if (count[(size_t) i] > 0) off[(size_t) i] = sum[(size_t) i] / count[(size_t) i];
            for (int i = 0; i < 16; ++i)
                if (count[(size_t) i] == 0)
                    for (int alt : { (i + 8) % 16, (i + 4) % 16, (i + 12) % 16 })
                        if (count[(size_t) alt] > 0) { off[(size_t) i] = off[(size_t) alt]; break; }

            // The downbeat is the reference: move everything so step 0 sits on the grid.
            const double ref = count[0] > 0 ? off[0] : 0.0;
            for (int i = 0; i < 16; ++i) res.groove.offsets[(size_t) i] = (float) (off[(size_t) i] - ref);

            if (res.groove.isStraight()) { res.message = "The notes are exactly on the grid: there is no feel to take"; return res; }
            res.ok = true;
            return res;
        }

        uint32_t readVar (const std::vector<uint8_t>& f, size_t& i, size_t end)
        {
            uint32_t v = 0;
            for (int n = 0; n < 4 && i < end; ++n)
            {
                const uint8_t b = f[i++];
                v = (v << 7) | (b & 0x7F);
                if (! (b & 0x80)) break;
            }
            return v;
        }
    }

    GrooveResult grooveFromMidiFile (const std::vector<uint8_t>& f)
    {
        GrooveResult bad;
        if (f.size() < 14 || f[0] != 'M' || f[1] != 'T' || f[2] != 'h' || f[3] != 'd') { bad.message = "This is not a MIDI file"; return bad; }
        const int numTracks = (f[10] << 8) | f[11];
        const int division = (f[12] << 8) | f[13];
        if (division & 0x8000 || division == 0) { bad.message = "MIDI files with SMPTE timing are not supported"; return bad; }

        std::vector<uint32_t> onTicks;
        uint32_t lastTick = 0, tempoUs = 500000;
        bool tempoSeen = false;
        size_t i = 8 + ((size_t) f[4] << 24 | (size_t) f[5] << 16 | (size_t) f[6] << 8 | f[7]);
        for (int t = 0; t < numTracks && i + 8 <= f.size(); ++t)
        {
            if (f[i] != 'M' || f[i + 1] != 'T' || f[i + 2] != 'r' || f[i + 3] != 'k') break;
            const size_t len = (size_t) f[i + 4] << 24 | (size_t) f[i + 5] << 16 | (size_t) f[i + 6] << 8 | f[i + 7];
            size_t p = i + 8;
            const size_t end = std::min (f.size(), p + len);
            uint32_t tick = 0;
            uint8_t running = 0;
            while (p < end)
            {
                tick += readVar (f, p, end);
                if (p >= end) break;
                uint8_t st = f[p];
                if (st == 0xFF)
                {
                    if (p + 2 > end) break;
                    const uint8_t type = f[p + 1];
                    p += 2;
                    const uint32_t l = readVar (f, p, end);
                    if (type == 0x51 && l == 3 && p + 3 <= end && ! tempoSeen)
                    { tempoUs = (uint32_t) (f[p] << 16 | f[p + 1] << 8 | f[p + 2]); tempoSeen = true; }
                    p += l;
                    continue;
                }
                if (st == 0xF0 || st == 0xF7) { ++p; p += readVar (f, p, end); continue; }
                if (st & 0x80) { running = st; ++p; } else st = running;
                if (st < 0x80) break;   // broken file
                const int type = st & 0xF0;
                const int need = (type == 0xC0 || type == 0xD0) ? 1 : 2;
                if (p + (size_t) need > end) break;
                if (type == 0x90 && f[p + 1] > 0) onTicks.push_back (tick);
                p += (size_t) need;
            }
            lastTick = std::max (lastTick, tick);
            i = end;
        }
        if (onTicks.empty()) { bad.message = "No notes in this MIDI file"; return bad; }

        std::vector<double> pos;
        pos.reserve (onTicks.size());
        const double ticksPer16 = division / 4.0;
        for (auto tk : onTicks) pos.push_back (tk / ticksPer16);
        const int bars = std::max (1, (int) std::ceil ((double) std::max (lastTick, onTicks.back()) / (division * 4.0) - 1e-6));
        return fromPositions (pos, bars, 60000000.0 / tempoUs);
    }

    GrooveResult grooveFromHits (const std::vector<double>& hits, double loopSeconds)
    {
        GrooveResult bad;
        if (loopSeconds < 0.5) { bad.message = "The loop is too short"; return bad; }
        if (hits.size() < 4) { bad.message = "Too few drum hits found in the loop"; return bad; }

        // How many bars? The one that gives the most likely tempo for a break (85-165 BPM).
        int bestBars = 1; double bestScore = 1e9;
        for (int bars : { 1, 2, 4, 8 })
        {
            const double bpm = 240.0 * bars / loopSeconds;
            const double score = bpm < 70 || bpm > 200 ? 1e6 + std::abs (bpm - 120) : std::abs (std::log2 (bpm / 120.0));
            if (score < bestScore) { bestScore = score; bestBars = bars; }
        }
        const double sixteenth = loopSeconds / (16.0 * bestBars);
        std::vector<double> pos;
        for (double h : hits) pos.push_back (h / sixteenth);
        return fromPositions (pos, bestBars, 240.0 * bestBars / loopSeconds);
    }

    std::vector<double> detectHits (const float* x, int n, double sr)
    {
        std::vector<double> hits;
        if (x == nullptr || n <= 0 || sr <= 0) return hits;

        // Energy of a slightly brightened signal in short frames, then the rises in energy.
        const int hop = std::max (32, (int) (sr * 0.0025));   // 2.5 ms
        const int frames = n / hop;
        if (frames < 8) return hits;
        std::vector<double> env ((size_t) frames, 0.0);
        float prev = 0.0f;
        for (int fi = 0; fi < frames; ++fi)
        {
            double e = 0;
            for (int k = 0; k < hop; ++k)
            {
                const float s = x[fi * hop + k];
                const float d = s - 0.6f * prev;   // pre-emphasis: transients stand out
                prev = s;
                e += (double) d * d;
            }
            env[(size_t) fi] = std::log10 (1e-10 + e / hop);
        }
        // Before the first frame counts as silence, so a hit right at the start of the loop is found too.
        const double floorEnv = *std::min_element (env.begin(), env.end());
        auto envAt = [&] (int fi) { return fi < 0 ? floorEnv : env[(size_t) fi]; };
        std::vector<double> rise ((size_t) frames, 0.0);
        for (int fi = 0; fi < frames; ++fi)
            rise[(size_t) fi] = std::max (0.0, envAt (fi) - std::max (envAt (fi - 1), envAt (fi - 2)));

        const double mean = std::accumulate (rise.begin(), rise.end(), 0.0) / frames;
        double var = 0;
        for (double r : rise) var += (r - mean) * (r - mean);
        const double sd = std::sqrt (var / frames);
        const double thresh = mean + 2.0 * sd;
        const double peakEnv = *std::max_element (env.begin(), env.end());

        const int minGap = (int) (0.06 * sr / hop);   // 60 ms between hits
        int last = -minGap;
        for (int fi = 0; fi < frames - 1; ++fi)
        {
            const double r = rise[(size_t) fi];
            if (r < thresh || r < 0.15) continue;
            if ((fi > 0 && r < rise[(size_t) fi - 1]) || r < rise[(size_t) fi + 1]) continue;   // local peak
            if (env[(size_t) fi] < peakEnv - 3.5) continue;                          // too quiet (ghost notes / noise)
            if (fi - last < minGap) continue;
            last = fi;
            hits.push_back ((double) (fi * hop) / sr);
        }
        return hits;
    }
}
