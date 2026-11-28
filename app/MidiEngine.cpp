#include "MidiEngine.h"

#include <algorithm>

namespace swtd::mididoc
{
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    struct MidiEngine::InputHandler : public juce::MidiInputCallback
    {
        InputHandler (uint16_t idx, SpscFifo<MidiEvent>& f, std::atomic<double>& last, std::atomic<uint64_t>& count)
            : index (idx), fifo (f), lastActivity (last), messages (count) {}

        // Runs on the operating system's MIDI thread: no locks, no allocation.
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
        {
            const double t = m.getTimeStamp() > 0.0 ? m.getTimeStamp() * 1000.0 : nowMs();
            fifo.push (MidiEvent::make (t, index, m.getRawData(), (uint32_t) m.getRawDataSize()));
            lastActivity.store (t, std::memory_order_relaxed);
            messages.fetch_add (1, std::memory_order_relaxed);
        }

        uint16_t index;
        SpscFifo<MidiEvent>& fifo;
        std::atomic<double>& lastActivity;
        std::atomic<uint64_t>& messages;
    };

    struct MidiEngine::Port
    {
        Port (int idx, const juce::MidiDeviceInfo& info, bool inputPort)
            : index (idx), name (info.name), identifier (info.identifier), isInput (inputPort),
              fifo (inputPort ? 4096 : 2) {}

        int index;
        juce::String name, identifier;
        bool isInput;
        bool online = true, enabled = true;
        juce::String error;

        SpscFifo<MidiEvent> fifo;
        std::atomic<double> lastActivity { 0.0 };
        std::atomic<uint64_t> messages { 0 };

        std::unique_ptr<InputHandler> handler;
        std::unique_ptr<juce::MidiInput> input;
        std::unique_ptr<juce::MidiOutput> output;

        bool isOpen() const { return input != nullptr || output != nullptr; }
    };

    MidiEngine::MidiEngine()
        : deviceListConnection (juce::MidiDeviceListConnection::make ([this]
          {
              refreshPorts();
              if (onPortsChanged) onPortsChanged();
          }))
    {
        scratch.reserve (8192);
    }

    MidiEngine::~MidiEngine()
    {
        for (auto& p : ports) closePort (*p);
    }

    MidiEngine::Port* MidiEngine::findPort (const juce::String& identifier, bool isInput)
    {
        for (auto& p : ports)
            if (p->isInput == isInput && p->identifier == identifier)
                return p.get();
        return nullptr;
    }

    void MidiEngine::openPort (Port& p)
    {
        if (p.isOpen() || ! p.online || ! p.enabled)
            return;

        p.error.clear();
        if (p.isInput)
        {
            p.handler = std::make_unique<InputHandler> ((uint16_t) p.index, p.fifo, p.lastActivity, p.messages);
            p.input = juce::MidiInput::openDevice (p.identifier, p.handler.get());
            if (p.input != nullptr) p.input->start();
            else { p.handler.reset(); p.error = juce::String::fromUTF8 ("Could not open – the port may be in use by another app"); }
        }
        else
        {
            p.output = juce::MidiOutput::openDevice (p.identifier);
            if (p.output == nullptr) p.error = juce::String::fromUTF8 ("Could not open – the port may be in use by another app");
        }
    }

    void MidiEngine::closePort (Port& p)
    {
        if (p.input != nullptr) { p.input->stop(); p.input.reset(); }
        p.handler.reset();
        p.output.reset();
    }

    void MidiEngine::refreshPorts()
    {
        auto sync = [this] (const juce::Array<juce::MidiDeviceInfo>& available, bool isInput)
        {
            for (auto& p : ports)
                if (p->isInput == isInput)
                    p->online = false;

            for (const auto& info : available)
            {
                auto* p = findPort (info.identifier, isInput);
                if (p == nullptr)
                {
                    // Same device name coming back with a new identifier (common on Windows): reuse its row.
                    for (auto& existing : ports)
                        if (existing->isInput == isInput && ! existing->online && existing->name == info.name)
                        { existing->identifier = info.identifier; p = existing.get(); break; }
                }
                if (p == nullptr)
                {
                    ports.push_back (std::make_unique<Port> ((int) ports.size(), info, isInput));
                    p = ports.back().get();
                    p->enabled = ! disabledNames.contains (info.name);
                }
                p->online = true;
                p->name = info.name;
            }

            for (auto& p : ports)
                if (p->isInput == isInput)
                {
                    if (! p->online) { closePort (*p); p->error.clear(); }
                    else openPort (*p);
                }
        };

        sync (juce::MidiInput::getAvailableDevices(), true);
        sync (juce::MidiOutput::getAvailableDevices(), false);
    }

    std::vector<MidiEngine::PortView> MidiEngine::getPorts() const
    {
        std::vector<PortView> out;
        out.reserve (ports.size());
        for (auto& p : ports)
        {
            PortView v;
            v.index = p->index; v.name = p->name; v.identifier = p->identifier;
            v.isInput = p->isInput; v.online = p->online; v.enabled = p->enabled;
            v.open = p->isOpen(); v.error = p->error;
            v.lastActivityMs = p->lastActivity.load (std::memory_order_relaxed);
            v.messageCount = p->messages.load (std::memory_order_relaxed);
            out.push_back (v);
        }
        return out;
    }

    void MidiEngine::setPortEnabled (int portIndex, bool shouldBeEnabled)
    {
        if (! juce::isPositiveAndBelow (portIndex, (int) ports.size())) return;
        auto& p = *ports[(size_t) portIndex];
        p.enabled = shouldBeEnabled;

        if (shouldBeEnabled) { disabledNames.removeString (p.name); openPort (p); }
        else                 { disabledNames.addIfNotAlreadyThere (p.name); closePort (p); }

        if (onPortsChanged) onPortsChanged();
    }

    void MidiEngine::setDisabledPortNames (const juce::StringArray& names)
    {
        disabledNames = names;
        for (auto& p : ports)
        {
            p->enabled = ! disabledNames.contains (p->name);
            if (p->enabled) openPort (*p); else closePort (*p);
        }
    }

    juce::StringArray MidiEngine::getDisabledPortNames() const { return disabledNames; }

    void MidiEngine::drain (std::vector<MidiEvent>& out)
    {
        scratch.clear();
        MidiEvent e;
        for (auto& p : ports)
            if (p->isInput)
                while (p->fifo.pop (e))
                    scratch.push_back (e);

        std::stable_sort (scratch.begin(), scratch.end(),
                          [] (const MidiEvent& a, const MidiEvent& b) { return a.timeMs < b.timeMs; });
        out.insert (out.end(), scratch.begin(), scratch.end());
    }

    bool MidiEngine::sendTo (int outputPortIndex, const juce::MidiMessage& m)
    {
        if (! juce::isPositiveAndBelow (outputPortIndex, (int) ports.size())) return false;
        auto& p = *ports[(size_t) outputPortIndex];
        if (p.isInput || p.output == nullptr) return false;

        p.output->sendMessageNow (m);
        const double t = nowMs();
        p.lastActivity.store (t);
        p.messages.fetch_add (1);
        if (onSent)
            onSent (MidiEvent::make (t, (uint16_t) p.index, m.getRawData(), (uint32_t) m.getRawDataSize(), Direction::out));
        return true;
    }

    int MidiEngine::sendPanic()
    {
        int sent = 0;
        for (auto& p : ports)
        {
            if (p->isInput || p->output == nullptr) continue;
            for (int ch = 1; ch <= 16; ++ch)
            {
                sent += sendTo (p->index, juce::MidiMessage::controllerEvent (ch, 64, 0)) ? 1 : 0;   // sustain off
                sent += sendTo (p->index, juce::MidiMessage::allSoundOff (ch)) ? 1 : 0;              // CC 120
                sent += sendTo (p->index, juce::MidiMessage::allNotesOff (ch)) ? 1 : 0;              // CC 123
            }
        }
        return sent;
    }

    size_t MidiEngine::droppedEvents() const
    {
        size_t n = 0;
        for (auto& p : ports) n += p->fifo.getDropped();
        return n;
    }

    int MidiEngine::openOutputCount() const
    {
        int n = 0;
        for (auto& p : ports) if (! p->isInput && p->output != nullptr) ++n;
        return n;
    }
}
