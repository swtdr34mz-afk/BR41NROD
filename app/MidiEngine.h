#pragma once
// Owns every MIDI port. Receives on the system's MIDI threads, hands events to the
// app through one lock-free FIFO per input (each FIFO has exactly one producer).

#include <juce_audio_devices/juce_audio_devices.h>

#include "MidiEvent.h"
#include "SpscFifo.h"

#include <atomic>
#include <memory>
#include <vector>

namespace swtd::mididoc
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
            juce::String error;    // e.g. "in use by another app"
            double lastActivityMs = 0.0;
            uint64_t messageCount = 0;
        };

        MidiEngine();
        ~MidiEngine();

        // Message thread only ------------------------------------------------
        void refreshPorts();                                      // called on start and on device changes
        std::vector<PortView> getPorts() const;
        void setPortEnabled (int portIndex, bool shouldBeEnabled);
        void setDisabledPortNames (const juce::StringArray& names);
        juce::StringArray getDisabledPortNames() const;

        // Moves everything received since the last call into `out`, sorted by time.
        void drain (std::vector<MidiEvent>& out);

        // Sends All Notes Off, All Sound Off and Sustain Off on all 16 channels of every
        // open output. Sent messages are reported through onSent. Returns number of messages.
        int sendPanic();
        bool sendTo (int outputPortIndex, const juce::MidiMessage& m);

        size_t droppedEvents() const;
        int openOutputCount() const;

        std::function<void()> onPortsChanged;            // message thread
        std::function<void (const MidiEvent&)> onSent;   // message thread

    private:
        struct Port;
        struct InputHandler;

        Port* findPort (const juce::String& identifier, bool isInput);
        void openPort (Port&);
        void closePort (Port&);

        std::vector<std::unique_ptr<Port>> ports;   // never shrinks: index stays stable
        juce::StringArray disabledNames;
        juce::MidiDeviceListConnection deviceListConnection;
        std::vector<MidiEvent> scratch;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiEngine)
    };
}
