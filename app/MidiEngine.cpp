#include "MidiEngine.h"

#include <cmath>
#include <algorithm>
#include <thread>

namespace swtd::br41nrod
{
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    // =====================================================================================

    struct MidiEngine::InputHandler : public juce::MidiInputCallback
    {
        InputHandler (MidiEngine& e, uint16_t idx, SpscFifo<MidiEvent>& f, std::atomic<double>& last, std::atomic<uint64_t>& count)
            : engine (e), index (idx), fifo (f), lastActivity (last), messages (count) {}

        // Runs on the operating system's MIDI thread: no locks, no allocation.
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
        {
            const double t = m.getTimeStamp() > 0.0 ? m.getTimeStamp() * 1000.0 : nowMs();
            const auto* data = m.getRawData();
            const int size = m.getRawDataSize();

            engine.router.process (index, data, size, engine.sink);   // play first, log second
            fifo.push (MidiEvent::make (t, index, data, (uint32_t) size));
            lastActivity.store (t, std::memory_order_relaxed);
            messages.fetch_add (1, std::memory_order_relaxed);
        }

        MidiEngine& engine;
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

        // Real-time access to the output from any thread
        std::atomic<juce::MidiOutput*> rtOut { nullptr };
        std::atomic<int> rtUsers { 0 };

        bool isOpen() const { return input != nullptr || output != nullptr; }
    };

    class MidiEngine::ClockTimer : public juce::HighResolutionTimer
    {
    public:
        explicit ClockTimer (MidiEngine& e) : engine (e) {}
        ~ClockTimer() override { stopTimer(); }
        void hiResTimerCallback() override { engine.clockTick(); }
    private:
        MidiEngine& engine;
    };

    // =====================================================================================

    MidiEngine::MidiEngine()
        : deviceListConnection (juce::MidiDeviceListConnection::make ([this]
          {
              refreshPorts();
              if (onPortsChanged) onPortsChanged();
          }))
    {
        scratch.reserve (8192);
        router.setArpBank (&arps);
        timeline.start (nowMs(), 120.0);
        clockTimer = std::make_unique<ClockTimer> (*this);
        clockTimer->startTimer (1);
    }

    MidiEngine::~MidiEngine()
    {
        clockTimer = nullptr;
        for (int i = 0; i < numPorts.load(); ++i) closePort (*ports[(size_t) i]);
    }

    // ---- Ports ---------------------------------------------------------------------------

    MidiEngine::Port* MidiEngine::findPort (const juce::String& identifier, bool isInput)
    {
        for (int i = 0; i < numPorts.load(); ++i)
            if (ports[(size_t) i]->isInput == isInput && ports[(size_t) i]->identifier == identifier)
                return ports[(size_t) i].get();
        return nullptr;
    }

    int MidiEngine::findPortByName (const juce::String& name, bool isInput) const
    {
        for (int i = 0; i < numPorts.load(); ++i)
            if (ports[(size_t) i]->isInput == isInput && ports[(size_t) i]->name == name)
                return i;
        return -1;
    }

    void MidiEngine::openPort (Port& p)
    {
        if (p.isOpen() || ! p.online || ! p.enabled)
            return;

        p.error.clear();
        const auto busy = juce::String::fromUTF8 ("Could not open – the port may be in use by another app");
        if (p.isInput)
        {
            p.handler = std::make_unique<InputHandler> (*this, (uint16_t) p.index, p.fifo, p.lastActivity, p.messages);
            p.input = juce::MidiInput::openDevice (p.identifier, p.handler.get());
            if (p.input != nullptr) p.input->start();
            else { p.handler.reset(); p.error = busy; }
        }
        else
        {
            p.output = juce::MidiOutput::openDevice (p.identifier);
            if (p.output == nullptr) p.error = busy;
            p.rtOut.store (p.output.get());
        }
    }

    void MidiEngine::closePort (Port& p)
    {
        const bool hadInput = p.input != nullptr;
        if (p.input != nullptr) { p.input->stop(); p.input.reset(); }
        p.handler.reset();

        // Make sure no other thread is in the middle of sending before the output goes away.
        p.rtOut.store (nullptr);
        while (p.rtUsers.load() != 0) std::this_thread::yield();
        p.output.reset();

        // A controller that disappears mid-note must not leave notes hanging on the synths.
        if (hadInput) router.releaseAllFrom (p.index, sink);
    }

    void MidiEngine::refreshPorts()
    {
        auto sync = [this] (const juce::Array<juce::MidiDeviceInfo>& available, bool isInput)
        {
            for (int i = 0; i < numPorts.load(); ++i)
                if (ports[(size_t) i]->isInput == isInput)
                    ports[(size_t) i]->online = false;

            for (const auto& info : available)
            {
                auto* p = findPort (info.identifier, isInput);
                if (p == nullptr)
                {
                    // Same device name back with a new identifier (common on Windows): reuse its slot.
                    for (int i = 0; i < numPorts.load(); ++i)
                    {
                        auto& existing = ports[(size_t) i];
                        if (existing->isInput == isInput && ! existing->online && existing->name == info.name)
                        { existing->identifier = info.identifier; p = existing.get(); break; }
                    }
                }
                if (p == nullptr)
                {
                    const int n = numPorts.load();
                    if (n >= maxPorts) continue;   // 64 ports is far beyond any real rig
                    ports[(size_t) n] = std::make_unique<Port> (n, info, isInput);
                    p = ports[(size_t) n].get();
                    p->enabled = ! disabledNames.contains (info.name);
                    numPorts.store (n + 1, std::memory_order_release);
                }
                p->online = true;
                p->name = info.name;
            }

            for (int i = 0; i < numPorts.load(); ++i)
            {
                auto& p = *ports[(size_t) i];
                if (p.isInput != isInput) continue;
                if (! p.online) { if (p.isOpen()) closePort (p); p.error.clear(); }
                else openPort (p);
            }
        };

        sync (juce::MidiInput::getAvailableDevices(), true);
        sync (juce::MidiOutput::getAvailableDevices(), false);
    }

    std::vector<MidiEngine::PortView> MidiEngine::getPorts() const
    {
        std::vector<PortView> out;
        out.reserve ((size_t) numPorts.load());
        for (int i = 0; i < numPorts.load(); ++i)
        {
            const auto& p = *ports[(size_t) i];
            PortView v;
            v.index = p.index; v.name = p.name; v.identifier = p.identifier;
            v.isInput = p.isInput; v.online = p.online; v.enabled = p.enabled;
            v.open = p.isOpen(); v.error = p.error;
            v.lastActivityMs = p.lastActivity.load (std::memory_order_relaxed);
            v.messageCount = p.messages.load (std::memory_order_relaxed);
            out.push_back (v);
        }
        return out;
    }

    void MidiEngine::setPortEnabled (int portIndex, bool shouldBeEnabled)
    {
        if (! juce::isPositiveAndBelow (portIndex, numPorts.load())) return;
        auto& p = *ports[(size_t) portIndex];
        p.enabled = shouldBeEnabled;

        if (shouldBeEnabled) { disabledNames.removeString (p.name); openPort (p); }
        else                 { disabledNames.addIfNotAlreadyThere (p.name); closePort (p); }

        if (onPortsChanged) onPortsChanged();
    }

    void MidiEngine::setDisabledPortNames (const juce::StringArray& names)
    {
        disabledNames = names;
        for (int i = 0; i < numPorts.load(); ++i)
        {
            auto& p = *ports[(size_t) i];
            p.enabled = ! disabledNames.contains (p.name);
            if (p.enabled) openPort (p); else closePort (p);
        }
    }

    juce::StringArray MidiEngine::getDisabledPortNames() const { return disabledNames; }

    void MidiEngine::drain (std::vector<MidiEvent>& out)
    {
        scratch.clear();
        MidiEvent e;
        for (int i = 0; i < numPorts.load(); ++i)
            if (ports[(size_t) i]->isInput)
                while (ports[(size_t) i]->fifo.pop (e))
                    scratch.push_back (e);

        std::stable_sort (scratch.begin(), scratch.end(),
                          [] (const MidiEvent& a, const MidiEvent& b) { return a.timeMs < b.timeMs; });
        out.insert (out.end(), scratch.begin(), scratch.end());
    }

    size_t MidiEngine::droppedEvents() const
    {
        size_t n = 0;
        for (int i = 0; i < numPorts.load(); ++i) n += ports[(size_t) i]->fifo.getDropped();
        return n;
    }

    // ---- Sending -------------------------------------------------------------------------

    void MidiEngine::rtSend (int dst, const uint8_t* bytes, int size) noexcept
    {
        if (dst < 0 || dst >= numPorts.load (std::memory_order_acquire) || size <= 0) return;
        auto& p = *ports[(size_t) dst];
        p.rtUsers.fetch_add (1);
        if (auto* out = p.rtOut.load())
        {
            out->sendMessageNow (juce::MidiMessage (bytes, size));
            p.lastActivity.store (nowMs(), std::memory_order_relaxed);
            p.messages.fetch_add (1, std::memory_order_relaxed);
        }
        p.rtUsers.fetch_sub (1);
    }

    void MidiEngine::routerSink (void* ctx, int dst, const uint8_t* b, int n) noexcept
    {
        static_cast<MidiEngine*> (ctx)->rtSend (dst, b, n);
    }

    bool MidiEngine::sendTo (int outputPortIndex, const juce::MidiMessage& m)
    {
        if (! juce::isPositiveAndBelow (outputPortIndex, numPorts.load())) return false;
        auto& p = *ports[(size_t) outputPortIndex];
        if (p.isInput || p.output == nullptr) return false;

        rtSend (outputPortIndex, m.getRawData(), m.getRawDataSize());
        if (onSent)
            onSent (MidiEvent::make (nowMs(), (uint16_t) p.index, m.getRawData(), (uint32_t) m.getRawDataSize(), Direction::out));
        return true;
    }

    int MidiEngine::sendPanic()
    {
        arps.releaseAll (sink);   // latched arps stop too
        int sent = 0;
        for (int i = 0; i < numPorts.load(); ++i)
        {
            auto& p = *ports[(size_t) i];
            if (p.isInput || p.output == nullptr) continue;
            for (int ch = 1; ch <= 16; ++ch)
            {
                sent += sendTo (p.index, juce::MidiMessage::controllerEvent (ch, 64, 0)) ? 1 : 0;   // sustain off
                sent += sendTo (p.index, juce::MidiMessage::allSoundOff (ch)) ? 1 : 0;              // CC 120
                sent += sendTo (p.index, juce::MidiMessage::allNotesOff (ch)) ? 1 : 0;              // CC 123
            }
        }
        return sent;
    }

    // ---- Master clock --------------------------------------------------------------------

    void MidiEngine::setClockDestinations (std::vector<ClockDestination> d)
    {
        double minOffset = 0.0;
        for (const auto& x : d) minOffset = std::min (minOffset, x.offsetMs);

        const juce::SpinLock::ScopedLockType sl (clockLock);
        const double now = nowMs();
        std::vector<DestState> fresh;
        for (const auto& x : d)
        {
            const double delay = x.offsetMs - minOffset;   // everything >= 0
            int64_t next = nextMusicalTick (now - delay);
            bool pending = false;
            for (const auto& old : clockDests)
                if (old.port == x.port) { next = old.nextTick; pending = old.pendingStart; }
            fresh.push_back ({ x.port, delay, next, pending });
        }
        clockDests = std::move (fresh);
    }

    void MidiEngine::setClockSendWhileStopped (bool b)
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        sendWhileStopped = b;
    }

    void MidiEngine::setTempo (double bpm)
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        timeline.setBpm (bpm, nowMs());
    }

    double MidiEngine::getTempo() const
    {
        return timeline.bpm();
    }

    void MidiEngine::nudgeClock (double ms)
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        timeline.nudge (ms);
    }

    void MidiEngine::startTransport()
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        const double startAt = nowMs() + 15.0;   // small lead so every device gets Start before the first tick
        timeline.start (startAt, timeline.bpm());
        for (auto& d : clockDests) { d.nextTick = 0; d.pendingStart = true; }
        transportStartMs = startAt;
        transportRunning.store (true);
    }

    void MidiEngine::stopTransport()
    {
        std::vector<int> dests;
        {
            const juce::SpinLock::ScopedLockType sl (clockLock);
            transportRunning.store (false);
            for (auto& d : clockDests) { d.pendingStart = false; dests.push_back (d.port); }
        }
        const uint8_t stop[1] = { 0xFC };
        for (int port : dests) rtSend (port, stop, 1);
    }

    int64_t MidiEngine::ticksSinceStart() const
    {
        if (! transportRunning.load()) return -1;
        const double now = nowMs();
        return now < transportStartMs ? 0 : timeline.tickAt (now);
    }

    double MidiEngine::barStartBefore (double ms) const
    {
        if (! transportRunning.load()) return ms;
        const juce::SpinLock::ScopedLockType sl (clockLock);
        if (ms < transportStartMs) return ms;
        const int64_t tick = timeline.tickAt (ms);
        const int64_t barTick = (tick / (4 * ClockTimeline::ppqn)) * (4 * ClockTimeline::ppqn);
        return timeline.tickTime (barTick);
    }

    void MidiEngine::setGroove (const Groove& g)
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        groove = g;
        const double now = nowMs();
        for (auto& d : clockDests) if (! d.pendingStart) d.nextTick = nextMusicalTick (now - d.delayMs);
    }

    int64_t MidiEngine::nextMusicalTick (double realMs) const
    {
        return (int64_t) std::floor (groove.unwarpTicks (timeline.tickPosition (realMs)) + 1e-9) + 1;
    }

    void MidiEngine::clockTick()
    {
        const juce::SpinLock::ScopedLockType sl (clockLock);
        const double now = nowMs();
        const bool running = transportRunning.load();

        arps.process (groove.unwarpTicks (timeline.tickPosition (now)), sink);   // arps follow the groove

        for (auto& d : clockDests)
        {
            if (! running && ! sendWhileStopped)
            {
                d.nextTick = nextMusicalTick (now - d.delayMs);
                continue;
            }
            for (int guard = 0; guard < 8; ++guard)
            {
                const double due = timeline.timeAtTick (groove.warpTicks ((double) d.nextTick)) + d.delayMs;
                if (due > now) break;
                if (now - due > 100.0)   // laptop was busy or asleep: jump ahead instead of a burst of ticks
                {
                    d.nextTick = nextMusicalTick (now - d.delayMs);
                    break;
                }
                if (d.pendingStart && d.nextTick == 0)
                {
                    const uint8_t spp[3] = { 0xF2, 0, 0 }, start[1] = { 0xFA };
                    rtSend (d.port, spp, 3);
                    rtSend (d.port, start, 1);
                    d.pendingStart = false;
                }
                const uint8_t tick[1] = { 0xF8 };
                rtSend (d.port, tick, 1);
                ++d.nextTick;
            }
        }
    }
}
