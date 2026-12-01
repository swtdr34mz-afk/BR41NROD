#pragma once
// Owns every MIDI port, the router and the master clock.
//
// Threads:
//  - MIDI input threads (one per input, from the OS): log FIFO + router -> outputs. No locks, no allocation.
//  - Clock thread (1 ms high-resolution timer): sends 0xF8 ticks, Start/Stop.
//  - Message thread: everything else (opening ports, settings, UI).

#include <juce_audio_devices/juce_audio_devices.h>

#include "Arp.h"
#include "Clock.h"
#include "Groove.h"
#include "MidiEvent.h"
#include "Routing.h"
#include "SpscFifo.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace swtd::br41nrod
{
    class MidiEngine
    {
    public:
        struct PortView
        {
            int index = -1;
            juce::String name, identifier;
            bool isInput = true;
            bool online = false;   // device currently present
            bool enabled = true;   // user wants it open
            bool open = false;     // actually opened
            juce::String error;
            double lastActivityMs = 0.0;
            uint64_t messageCount = 0;
        };

        struct ClockDestination { int port = -1; double offsetMs = 0.0; };

        MidiEngine();
        ~MidiEngine();

        // ---- Ports (message thread) ----------------------------------------------------
        void refreshPorts();
        std::vector<PortView> getPorts() const;
        int findPortByName (const juce::String& name, bool isInput) const;   // -1 if unknown
        void setPortEnabled (int portIndex, bool shouldBeEnabled);
        void setDisabledPortNames (const juce::StringArray& names);
        juce::StringArray getDisabledPortNames() const;

        void drain (std::vector<MidiEvent>& out);   // incoming events since last call, time-sorted
        bool sendTo (int outputPortIndex, const juce::MidiMessage& m);   // logged through onSent
        int sendPanic();
        size_t droppedEvents() const;

        // ---- Routing ------------------------------------------------------------------
        void setRouteTable (RouteTable t) { router.setTable (std::move (t)); }

        // ---- Chords & arpeggiators (message thread) --------------------------------------
        void configureArp (int slot, const ArpSettings& s, int dstPort, int channel0) { arps.configure (slot, s, dstPort, channel0, sink); }
        void disableArpsExcept (const std::array<bool, ArpBank::numSlots>& keep) { arps.disableAllExcept (keep, sink); }
        bool isArpSounding (int slot) const { return arps.isSounding (slot); }

        // ---- Master clock (message thread) ---------------------------------------------
        void setClockDestinations (std::vector<ClockDestination> d);
        void setClockSendWhileStopped (bool b);
        void setTempo (double bpm);
        double getTempo() const;
        void nudgeClock (double ms);
        void setGroove (const Groove&);       // shuffle / feel of the master clock (and the arps)
        void startTransport();
        void stopTransport();
        bool isTransportRunning() const { return transportRunning.load(); }
        int64_t ticksSinceStart() const;   // -1 when stopped
        double barStartBefore (double ms) const;   // start of the 4/4 bar that contains `ms` (ms itself when stopped)

        std::function<void()> onPortsChanged;            // message thread
        std::function<void (const MidiEvent&)> onSent;   // message thread

    private:
        struct Port;
        struct InputHandler;
        class ClockTimer;

        Port* findPort (const juce::String& identifier, bool isInput);
        void openPort (Port&);
        void closePort (Port&);

        // Any thread. Lock-free: waits for nothing, allocates nothing.
        void rtSend (int dstPort, const uint8_t* bytes, int size) noexcept;
        static void routerSink (void* ctx, int dst, const uint8_t* b, int n) noexcept;

        std::array<std::unique_ptr<Port>, maxPorts> ports;   // never moves: MIDI threads index into it
        std::atomic<int> numPorts { 0 };
        juce::StringArray disabledNames;
        std::vector<MidiEvent> scratch;

        ArpBank arps;
        Router router;
        Router::Sink sink { &MidiEngine::routerSink, this };

        // Master clock state (shared with the clock thread under clockLock)
        mutable juce::SpinLock clockLock;
        ClockTimeline timeline;
        Groove groove;
        int64_t nextMusicalTick (double realMs) const;   // first clock tick after this moment, with the groove
        struct DestState { int port; double delayMs; int64_t nextTick; bool pendingStart; };
        std::vector<DestState> clockDests;
        bool sendWhileStopped = true;
        std::atomic<bool> transportRunning { false };
        double transportStartMs = 0;
        std::unique_ptr<ClockTimer> clockTimer;
        void clockTick();

        juce::MidiDeviceListConnection deviceListConnection;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiEngine)
    };
}
