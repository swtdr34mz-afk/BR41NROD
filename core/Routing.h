#pragma once
// Real-time MIDI router: zones (key ranges), layers (velocity windows), channel remap,
// transpose, velocity curves, CC remapping, message-type filters, muted destinations,
// and "blocked" trigger messages that control the app instead of playing a sound.
//
// The table is built on the message thread and swapped in atomically.
// process() runs on the MIDI input thread: no locks, no allocation.

#include "MidiSink.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace swtd::br41nrod
{
    constexpr int maxPorts = 64;

    // Bits for Route::passMask
    namespace Pass
    {
        constexpr uint32_t notes = 1u << 0, controllers = 1u << 1, program = 1u << 2, pitchBend = 1u << 3,
                           aftertouch = 1u << 4, sysEx = 1u << 5, clock = 1u << 6, transport = 1u << 7;
        constexpr uint32_t performance = notes | controllers | program | pitchBend | aftertouch; // default
        constexpr uint32_t everything = performance | sysEx | clock | transport;
    }

    struct CcMap { uint8_t from = 0, to = 0; };

    struct Route
    {
        int srcPort = -1;            // input port index, -1 = any input
        int dstPort = -1;            // output port index
        int srcChannel = 0;          // 0 = any
        int dstChannel = 0;          // 0 = keep
        int lowNote = 0, highNote = 127;
        int transpose = 0;           // semitones
        int velMin = 1, velMax = 127;// layer window: notes outside are not sent
        int velCurve = 0;            // -100 (harder) .. +100 (softer notes play louder)
        int fixedVelocity = 0;       // 1..127 forces every velocity, 0 = off
        uint32_t passMask = Pass::performance;
        std::array<CcMap, 8> ccMaps {};
        int numCcMaps = 0;
        int chord = 0;               // chordShape() index, 0 = single note
        int arpSlot = -1;            // ArpBank slot that plays this zone's notes, -1 = play directly
    };

    struct Trigger                   // a message that drives the app and is not passed on
    {
        int srcPort = -1;
        bool isNote = true;          // note number or CC number
        int channel = 0;             // 0 = any
        int number = 0;
    };

    struct RouteTable
    {
        std::vector<Route> routes;
        std::vector<Trigger> blocked;
        std::array<bool, maxPorts> mutedOutputs {};
    };

    uint8_t applyVelocity (const Route& r, int velocity);
    bool matchesTrigger (const Trigger& t, int srcPort, const uint8_t* bytes, int size);

    class ArpBank;

    class Router
    {
    public:
        using Sink = MidiSink;

        Router();
        ~Router();

        // Set once before any MIDI flows. Zones with an arpSlot hand their notes to it.
        void setArpBank (ArpBank* bank) noexcept { arps = bank; }

        // Message thread. Waits briefly until no MIDI thread uses the previous table.
        void setTable (RouteTable table);

        // MIDI input thread for `srcPort` (one thread per source port at a time).
        void process (int srcPort, const uint8_t* bytes, int size, const Sink& sink) noexcept;

        // Message thread: forget held notes for a port (e.g. after it disappeared).
        // Returns note-offs that should be sent so nothing hangs.
        void releaseAllFrom (int srcPort, const Sink& sink) noexcept;

        int heldTargetCount() const noexcept;

    private:
        // dst >= arpTarget means "arp slot (dst - arpTarget)" instead of an output port.
        static constexpr int arpTarget = 128;
        struct Target { uint8_t dst, channel, note; };
        struct Held { uint8_t count = 0; std::array<Target, 12> targets {}; };   // e.g. 4-note chord x 3 layers

        ArpBank* arps = nullptr;

        std::atomic<RouteTable*> table { nullptr };
        std::atomic<int> readers { 0 };
        std::vector<Held> held; // [srcPort][16][128]

        Held& slot (int port, int ch0, int note) noexcept { return held[(size_t) ((port * 16 + ch0) * 128 + note)]; }
        void noteOff (int srcPort, int ch0, int note, const Sink& sink) noexcept;
    };
}
