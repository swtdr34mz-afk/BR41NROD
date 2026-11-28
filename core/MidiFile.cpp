#include "MidiFile.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace swtd::br41nrod
{
    double msToTicks (double t, double startMs, const std::vector<TempoPoint>& tempo, int ppq)
    {
        if (t <= startMs) return 0.0;
        double ticks = 0.0, segStart = startMs;
        double bpm = tempo.empty() ? 120.0 : tempo.front().bpm;
        for (size_t i = 1; i < tempo.size(); ++i)
        {
            const double at = std::max (tempo[i].timeMs, startMs);
            if (at >= t) break;
            ticks += (at - segStart) / 60000.0 * bpm * ppq;
            segStart = at;
            bpm = tempo[i].bpm;
        }
        return ticks + (t - segStart) / 60000.0 * bpm * ppq;
    }

    namespace
    {
        void putVar (std::vector<uint8_t>& o, uint32_t v)
        {
            uint8_t buf[5]; int n = 0;
            buf[n++] = (uint8_t) (v & 0x7F);
            while ((v >>= 7) != 0) buf[n++] = (uint8_t) (0x80 | (v & 0x7F));
            while (n > 0) o.push_back (buf[--n]);
        }

        void put32 (std::vector<uint8_t>& o, uint32_t v)
        {
            for (int s = 24; s >= 0; s -= 8) o.push_back ((uint8_t) (v >> s));
        }

        void putMetaText (std::vector<uint8_t>& o, uint8_t type, const std::string& text)
        {
            putVar (o, 0); o.push_back (0xFF); o.push_back (type);
            putVar (o, (uint32_t) text.size());
            o.insert (o.end(), text.begin(), text.end());
        }

        struct Timed { uint32_t tick; int order; std::array<uint8_t, 8> b; int n; };

        void emitTrack (std::vector<uint8_t>& file, std::vector<Timed>& ev, const std::string& name)
        {
            std::stable_sort (ev.begin(), ev.end(), [] (const Timed& a, const Timed& b)
                              { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
            std::vector<uint8_t> body;
            if (! name.empty()) putMetaText (body, 0x03, name);
            uint32_t last = 0;
            for (const auto& e : ev)
            {
                putVar (body, e.tick - last);
                last = e.tick;
                body.insert (body.end(), e.b.begin(), e.b.begin() + e.n);
            }
            putVar (body, 0); body.push_back (0xFF); body.push_back (0x2F); body.push_back (0x00);

            file.insert (file.end(), { 'M', 'T', 'r', 'k' });
            put32 (file, (uint32_t) body.size());
            file.insert (file.end(), body.begin(), body.end());
        }
    }

    std::vector<uint8_t> writeMidiFile (const std::string& title, const std::vector<RecordedTrack>& tracks,
                                        const std::vector<TempoPoint>& tempoIn, double startMs, double endMs, int ppq)
    {
        std::vector<TempoPoint> tempo = tempoIn;
        if (tempo.empty()) tempo.push_back ({ startMs, 120.0 });

        auto toTick = [&] (double ms) { return (uint32_t) std::lround (msToTicks (ms, startMs, tempo, ppq)); };

        std::vector<uint8_t> file;
        file.insert (file.end(), { 'M', 'T', 'h', 'd' });
        put32 (file, 6);
        file.push_back (0); file.push_back (1);                                     // type 1
        const auto numTracks = (uint16_t) (tracks.size() + 1);
        file.push_back ((uint8_t) (numTracks >> 8)); file.push_back ((uint8_t) numTracks);
        file.push_back ((uint8_t) (ppq >> 8)); file.push_back ((uint8_t) ppq);

        // Conductor track: title, 4/4, tempo map.
        {
            std::vector<Timed> ev;
            ev.push_back ({ 0, 0, { 0xFF, 0x58, 0x04, 4, 2, 24, 8 }, 7 });
            int order = 1;
            for (const auto& tp : tempo)
            {
                const auto us = (uint32_t) std::lround (60000000.0 / std::clamp (tp.bpm, 20.0, 300.0));
                ev.push_back ({ toTick (std::max (tp.timeMs, startMs)), order++,
                                { 0xFF, 0x51, 0x03, (uint8_t) (us >> 16), (uint8_t) (us >> 8), (uint8_t) us }, 6 });
            }
            emitTrack (file, ev, title);
        }

        for (const auto& tr : tracks)
        {
            std::vector<Timed> ev;
            std::array<std::array<bool, 128>, 16> on {};
            int order = 0;
            for (const auto& e : tr.events)
            {
                if (e.size < 1 || e.bytes[0] < 0x80 || e.bytes[0] >= 0xF0) continue;
                const int type = e.bytes[0] & 0xF0, ch = e.bytes[0] & 0x0F;
                const int need = (type == 0xC0 || type == 0xD0) ? 2 : 3;
                if (e.size < need) continue;

                Timed t { toTick (std::clamp (e.timeMs, startMs, endMs)), order++, {}, need };
                for (int i = 0; i < need; ++i) t.b[(size_t) i] = e.bytes[i];
                ev.push_back (t);

                if (type == 0x90 && e.bytes[2] > 0) on[(size_t) ch][e.bytes[1] & 0x7F] = true;
                else if (type == 0x80 || type == 0x90) on[(size_t) ch][e.bytes[1] & 0x7F] = false;
            }
            const uint32_t endTick = toTick (endMs);
            for (int ch = 0; ch < 16; ++ch)
                for (int n = 0; n < 128; ++n)
                    if (on[(size_t) ch][(size_t) n])
                        ev.push_back ({ endTick, order++, { (uint8_t) (0x80 | ch), (uint8_t) n, 0 }, 3 });
            emitTrack (file, ev, tr.name);
        }
        return file;
    }
}
