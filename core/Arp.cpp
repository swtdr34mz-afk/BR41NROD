#include "Arp.h"

#include <algorithm>
#include <cmath>

namespace swtd::br41nrod
{
    // ---- Chords -------------------------------------------------------------------------

    static const ChordShape chordShapes[] = {
        { "Single",  1, { 0 } },
        { "Major",   3, { 0, 4, 7 } },
        { "Minor",   3, { 0, 3, 7 } },
        { "Sus2",    3, { 0, 2, 7 } },
        { "Sus4",    3, { 0, 5, 7 } },
        { "7",       4, { 0, 4, 7, 10 } },
        { "Maj7",    4, { 0, 4, 7, 11 } },
        { "Min7",    4, { 0, 3, 7, 10 } },
        { "Min9",    5, { 0, 3, 7, 10, 14 } },
        { "Add9",    4, { 0, 4, 7, 14 } },
        { "Dim",     3, { 0, 3, 6 } },
        { "Power",   2, { 0, 7 } },
        { "Fifths",  3, { 0, 7, 12 } },
        { "Octave",  2, { 0, 12 } },
        { "Stack 4", 4, { 0, 5, 10, 15 } },   // quartal voicing, very "synth"
    };

    int chordTypeCount() { return (int) (sizeof (chordShapes) / sizeof (chordShapes[0])); }

    const ChordShape& chordShape (int type)
    {
        return chordShapes[(type >= 0 && type < chordTypeCount()) ? type : 0];
    }

    // ---- Arp tables ---------------------------------------------------------------------

    const char* arpModeName (int mode)
    {
        static const char* names[] = { "Off", "Up", "Down", "Up/Down", "Random", "As played" };
        return names[(mode >= 0 && mode < ArpMode::count) ? mode : 0];
    }

    static const ArpRate rates[] = {
        { "1/4", 24 }, { "1/8", 12 }, { "1/8T", 8 }, { "1/16", 6 }, { "1/16T", 4 }, { "1/32", 3 },
    };

    int arpRateCount() { return (int) (sizeof (rates) / sizeof (rates[0])); }
    const ArpRate& arpRate (int i) { return rates[(i >= 0 && i < arpRateCount()) ? i : 3]; }

    int arpRateIndexForTicks (int ticks)
    {
        for (int i = 0; i < arpRateCount(); ++i)
            if (rates[i].ticks == ticks) return i;
        return 3;
    }

    // ---- Arpeggiator --------------------------------------------------------------------

    void Arpeggiator::setSettings (const ArpSettings& s) noexcept
    {
        const bool latchWasOn = cfg.latch;
        cfg = s;
        cfg.octaves = std::clamp (cfg.octaves, 1, 4);
        cfg.gatePercent = std::clamp (cfg.gatePercent, 5, 100);
        if (cfg.rateTicks < 1) cfg.rateTicks = 6;

        if (latchWasOn && ! cfg.latch)   // latch switched off: keep only keys that are really down
        {
            int w = 0;
            for (int r = 0; r < numHeld; ++r)
                if (physical[held[(size_t) r].note]) held[(size_t) w++] = held[(size_t) r];
            numHeld = w;
            latchedRelease = false;
        }
    }

    void Arpeggiator::keyDown (uint8_t note, uint8_t velocity) noexcept
    {
        note &= 0x7F;
        if (cfg.latch && latchedRelease) { numHeld = 0; latchedRelease = false; }   // new chord replaces the latched one

        if (! physical[note]) { physical[note] = true; ++numPhysical; }

        for (int i = 0; i < numHeld; ++i)
            if (held[(size_t) i].note == note) { held[(size_t) i].velocity = velocity; return; }

        if (numHeld == maxHeld)   // full: forget the oldest
        {
            for (int i = 1; i < numHeld; ++i) held[(size_t) (i - 1)] = held[(size_t) i];
            --numHeld;
        }
        held[(size_t) numHeld++] = { note, velocity };
    }

    void Arpeggiator::keyUp (uint8_t note) noexcept
    {
        note &= 0x7F;
        if (physical[note]) { physical[note] = false; --numPhysical; }

        if (cfg.latch)
        {
            if (numPhysical == 0) latchedRelease = true;
            return;
        }
        for (int i = 0; i < numHeld; ++i)
            if (held[(size_t) i].note == note)
            {
                for (int j = i + 1; j < numHeld; ++j) held[(size_t) (j - 1)] = held[(size_t) j];
                --numHeld;
                return;
            }
    }

    int Arpeggiator::patternLength() const noexcept
    {
        if (numHeld == 0 || cfg.mode == ArpMode::off) return 0;
        const int n = numHeld * cfg.octaves;
        if (cfg.mode == ArpMode::upDown) return n > 1 ? 2 * n - 2 : 1;
        return n;
    }

    void Arpeggiator::patternAt (int pos, uint8_t& note, uint8_t& velocity, uint32_t& rng) const noexcept
    {
        const int len = patternLength();
        if (len == 0) { note = 0; velocity = 0; return; }

        // The ascending run over all octaves (or the played order for "as played").
        std::array<Key, maxHeld> order = held;
        if (cfg.mode != ArpMode::asPlayed)
            std::sort (order.begin(), order.begin() + numHeld, [] (const Key& a, const Key& b) { return a.note < b.note; });

        const int n = numHeld * cfg.octaves;
        int i = 0;
        pos = ((pos % len) + len) % len;
        switch (cfg.mode)
        {
            case ArpMode::down:    i = n - 1 - pos; break;
            case ArpMode::upDown:  i = pos < n ? pos : 2 * n - 2 - pos; break;
            case ArpMode::random:
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                i = (int) (rng % (uint32_t) n);
                break;
            default:               i = pos; break;
        }

        const Key& k = order[(size_t) (i % numHeld)];
        int out = k.note + 12 * (i / numHeld);
        while (out > 127) out -= 12;
        note = (uint8_t) out;
        velocity = k.velocity;
    }

    // ---- ArpBank ------------------------------------------------------------------------

    void ArpBank::stopNote (Slot& s, const MidiSink& sink) noexcept
    {
        if (s.soundingNote < 0) return;
        const uint8_t off[3] = { (uint8_t) (0x80 | (s.channel & 0x0F)), (uint8_t) s.soundingNote, 0 };
        sink (s.dst, off, 3);
        s.soundingNote = -1;
    }

    void ArpBank::step (Slot& s, int64_t stepIndex, double tickPos, const MidiSink& sink) noexcept
    {
        stopNote (s, sink);
        s.lastStep = stepIndex;

        const int len = s.arp.patternLength();
        if (len == 0) return;
        s.pos %= len;

        uint8_t note = 0, vel = 0;
        s.arp.patternAt (s.pos, note, vel, s.rng);
        s.pos = (s.pos + 1) % len;

        const uint8_t on[3] = { (uint8_t) (0x90 | (s.channel & 0x0F)), note, (uint8_t) std::max<int> (1, vel) };
        sink (s.dst, on, 3);
        s.soundingNote = note;

        const auto& cfg = s.arp.settings();
        const double stepStart = (double) stepIndex * cfg.rateTicks;
        const double from = std::max (stepStart, s.restartPending ? tickPos : stepStart);
        s.offAt = from + cfg.rateTicks * cfg.gatePercent / 100.0;
    }

    void ArpBank::configure (int slot, const ArpSettings& settings, int dstPort, int channel0, const MidiSink& sink) noexcept
    {
        if (slot < 0 || slot >= numSlots) return;
        auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        if (s.dst != dstPort || s.channel != channel0 || settings.mode == ArpMode::off) stopNote (s, sink);
        if (settings.mode == ArpMode::off) { s.arp.clear(); }
        if (s.arp.settings().rateTicks != settings.rateTicks) s.restartPending = true;
        s.arp.setSettings (settings);
        s.dst = dstPort;
        s.channel = channel0 & 0x0F;
        s.enabled = settings.mode != ArpMode::off;
    }

    void ArpBank::disableAllExcept (const std::array<bool, numSlots>& keep, const MidiSink& sink) noexcept
    {
        for (int i = 0; i < numSlots; ++i)
            if (! keep[(size_t) i])
            {
                auto& s = slots[(size_t) i];
                const Guard g (s.lock);
                stopNote (s, sink);
                s.arp.clear();
                s.enabled = false;
            }
    }

    void ArpBank::keyDown (int slot, uint8_t note, uint8_t velocity, double, const MidiSink&) noexcept
    {
        if (slot < 0 || slot >= numSlots) return;
        auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        if (! s.enabled) return;
        if (s.arp.heldCount() == 0) { s.restartPending = true; s.pos = 0; }   // first key plays at once (next ms)
        s.arp.keyDown (note, velocity);
    }

    void ArpBank::keyUp (int slot, uint8_t note, const MidiSink& sink) noexcept
    {
        if (slot < 0 || slot >= numSlots) return;
        auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        s.arp.keyUp (note);
        if (s.arp.heldCount() == 0) stopNote (s, sink);
    }

    void ArpBank::process (double tickPos, const MidiSink& sink) noexcept
    {
        for (auto& s : slots)
        {
            const Guard g (s.lock);
            if (! s.enabled) continue;

            if (s.soundingNote >= 0 && tickPos >= s.offAt) stopNote (s, sink);

            if (s.arp.heldCount() == 0)
            {
                stopNote (s, sink);
                s.restartPending = true;
                continue;
            }

            const int rate = s.arp.settings().rateTicks;
            const auto stepIndex = (int64_t) std::floor (tickPos / rate);
            if (s.restartPending)
            {
                step (s, stepIndex, tickPos, sink);
                s.restartPending = false;
            }
            else if (stepIndex != s.lastStep)
            {
                step (s, stepIndex, tickPos, sink);
            }
        }
    }

    void ArpBank::releaseSlot (int slot, const MidiSink& sink) noexcept
    {
        if (slot < 0 || slot >= numSlots) return;
        auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        stopNote (s, sink);
        s.arp.clear();
        s.restartPending = true;
    }

    void ArpBank::releaseAll (const MidiSink& sink) noexcept
    {
        for (int i = 0; i < numSlots; ++i) releaseSlot (i, sink);
    }

    bool ArpBank::isSounding (int slot) const noexcept
    {
        if (slot < 0 || slot >= numSlots) return false;
        const auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        return s.soundingNote >= 0;
    }

    int ArpBank::heldCount (int slot) const noexcept
    {
        if (slot < 0 || slot >= numSlots) return 0;
        const auto& s = slots[(size_t) slot];
        const Guard g (s.lock);
        return s.arp.heldCount();
    }
}
