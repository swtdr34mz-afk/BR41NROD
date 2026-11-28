#pragma once
// One-finger chords and a clock-synced arpeggiator per zone.
//
// Threads: notes come in on MIDI input threads, steps run on the 1 ms clock thread,
// settings change on the message thread. Each arp slot has its own tiny spin lock;
// every section under it is a few dozen instructions, no allocation.

#include "MidiSink.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace swtd::br41nrod
{
    // ---- Chords -------------------------------------------------------------------------
    struct ChordShape
    {
        const char* name;
        int count;                    // notes including the root
        std::array<int8_t, 6> steps;  // semitones above the played key
    };

    int chordTypeCount();
    const ChordShape& chordShape (int type);   // type 0 = single note (no chord)

    // ---- Arpeggiator ----------------------------------------------------------------------
    namespace ArpMode { enum : int { off = 0, up, down, upDown, random, asPlayed, count }; }
    const char* arpModeName (int mode);

    struct ArpRate { const char* name; int ticks; };   // ticks at 24 per quarter note
    int arpRateCount();
    const ArpRate& arpRate (int index);
    int arpRateIndexForTicks (int ticks);

    struct ArpSettings
    {
        int mode = ArpMode::off;
        int rateTicks = 6;        // 1/16
        int octaves = 1;          // 1..4
        int gatePercent = 50;     // 5..100 of a step
        bool latch = false;       // keep playing after the keys are released
    };

    // The pattern logic of a single arpeggiator. Not thread-safe on its own (ArpBank locks it).
    class Arpeggiator
    {
    public:
        static constexpr int maxHeld = 16;

        void setSettings (const ArpSettings& s) noexcept;
        const ArpSettings& settings() const noexcept { return cfg; }

        void keyDown (uint8_t note, uint8_t velocity) noexcept;
        void keyUp (uint8_t note) noexcept;
        void clear() noexcept { numHeld = 0; numPhysical = 0; physical.fill (false); latchedRelease = false; }

        int heldCount() const noexcept { return numHeld; }
        int patternLength() const noexcept;
        // Note and velocity for position `pos` of the current pattern (pos wraps).
        void patternAt (int pos, uint8_t& note, uint8_t& velocity, uint32_t& rng) const noexcept;

    private:
        ArpSettings cfg;
        struct Key { uint8_t note, velocity; };
        std::array<Key, maxHeld> held {};          // in the order they were played
        int numHeld = 0;
        std::array<bool, 128> physical {};         // keys really down (for latch)
        int numPhysical = 0;
        bool latchedRelease = false;               // all keys up while latched: next key starts a new chord
    };

    // A fixed set of arpeggiators, one per zone that uses one.
    class ArpBank
    {
    public:
        static constexpr int numSlots = 32;

        // Message thread. dstPort/channel0 are where the notes go. Changing them releases the sounding note.
        void configure (int slot, const ArpSettings& s, int dstPort, int channel0, const MidiSink& sink) noexcept;
        void disableAllExcept (const std::array<bool, numSlots>& keep, const MidiSink& sink) noexcept;

        // MIDI input thread.
        void keyDown (int slot, uint8_t note, uint8_t velocity, double tickPos, const MidiSink& sink) noexcept;
        void keyUp (int slot, uint8_t note, const MidiSink& sink) noexcept;

        // Clock thread, about every millisecond. tickPos = fractional master-clock ticks.
        void process (double tickPos, const MidiSink& sink) noexcept;

        // Any thread: stop everything now (panic, latch off).
        void releaseAll (const MidiSink& sink) noexcept;
        void releaseSlot (int slot, const MidiSink& sink) noexcept;

        bool isSounding (int slot) const noexcept;
        int heldCount (int slot) const noexcept;

    private:
        struct Slot
        {
            mutable std::atomic_flag lock = ATOMIC_FLAG_INIT;
            Arpeggiator arp;
            bool enabled = false;
            int dst = -1, channel = 0;
            int64_t lastStep = -1;
            int pos = 0;
            int soundingNote = -1;
            double offAt = 0.0;
            bool restartPending = true;
            uint32_t rng = 0x9E3779B9u;
        };

        struct Guard
        {
            explicit Guard (const std::atomic_flag& f) noexcept : flag (const_cast<std::atomic_flag&> (f))
            { while (flag.test_and_set (std::memory_order_acquire)) {} }
            ~Guard() { flag.clear (std::memory_order_release); }
            std::atomic_flag& flag;
        };

        static void stopNote (Slot& s, const MidiSink& sink) noexcept;
        static void step (Slot& s, int64_t stepIndex, double tickPos, const MidiSink& sink) noexcept;

        std::array<Slot, numSlots> slots;
    };
}
