#include "AppCore.h"

#include "Platform.h"

namespace swtd::mididoc
{
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    AppCore::AppCore (juce::PropertiesFile& s) : settings (s)
    {
        describeOptions.middleCOctave = settings.getIntValue ("middleCOctave", 3);
        engine.setDisabledPortNames (juce::StringArray::fromTokens (settings.getValue ("disabledPorts"), "\n", ""));

        juce::String error;
        if (sessionFile().existsAsFile() && ! Session::load (sessionFile(), session, error))
        {
            sessionFile().copyFileTo (sessionFile().withFileExtension (".broken.json"));
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Setlist could not be read",
                "MIDI Doctor started with an empty setlist. A copy of the old file was kept next to it.\n\n" + error);
        }

        engine.onPortsChanged = [this] { portsChanged(); };
        engine.refreshPorts();
        ports = engine.getPorts();
        for (const auto& p : ports) if (p.online && ! p.isInput) seenOnline.insert (p.name);

        setKeepAwake (session.keepAwake);
        engine.setClockSendWhileStopped (session.clockWhileStopped);
        engine.setTempo (session.song().bpm);
        rebuildRouting();
        startTimerHz (30);
    }

    AppCore::~AppCore()
    {
        stopTimer();
        session.save (sessionFile());
        platform::setKeepAwake (false);
    }

    juce::File AppCore::sessionFile() const
    {
        return settings.getFile().getSiblingFile ("MIDI Doctor Setlist.json");
    }

    // ---------------------------------------------------------------------------------------

    void AppCore::portsChanged()
    {
        ports = engine.getPorts();
        for (const auto& p : ports) if (p.online && ! p.isInput) seenOnline.insert (p.name);
        rebuildRouting();   // port indices may have changed
        sendChangeMessage();
    }

    void AppCore::rebuildRouting()
    {
        RouteTable t;
        const auto& song = session.song();

        for (const auto& z : song.zones)
        {
            Route r;
            r.srcPort = z.srcPort.isEmpty() ? -1 : engine.findPortByName (z.srcPort, true);
            if (z.srcPort.isNotEmpty() && r.srcPort < 0) continue;   // that controller is not here
            r.dstPort = engine.findPortByName (z.dstPort, false);
            if (r.dstPort < 0) continue;
            r.srcChannel = z.srcChannel; r.dstChannel = z.dstChannel;
            r.lowNote = z.lowNote; r.highNote = z.highNote; r.transpose = z.transpose;
            r.velMin = z.velMin; r.velMax = z.velMax; r.velCurve = z.velCurve; r.fixedVelocity = z.fixedVelocity;
            r.passMask = z.passMask;
            r.numCcMaps = (int) std::min<size_t> (z.ccMaps.size(), r.ccMaps.size());
            for (int i = 0; i < r.numCcMaps; ++i) r.ccMaps[(size_t) i] = z.ccMaps[(size_t) i];
            t.routes.push_back (r);
        }

        for (const auto& d : session.devices)
            if (d.muted)
                if (auto idx = engine.findPortByName (d.portName, false); idx >= 0 && idx < maxPorts)
                    t.mutedOutputs[(size_t) idx] = true;

        for (const auto& c : session.controls)
        {
            if (! c.block) continue;
            Trigger tr;
            tr.srcPort = c.srcPort.isEmpty() ? -1 : engine.findPortByName (c.srcPort, true);
            if (c.srcPort.isNotEmpty() && tr.srcPort < 0) continue;
            tr.isNote = c.isNote; tr.channel = c.channel; tr.number = c.number;
            t.blocked.push_back (tr);
        }
        engine.setRouteTable (std::move (t));

        std::vector<MidiEngine::ClockDestination> dests;
        for (const auto& d : session.devices)
            if (d.clockOn)
                if (auto idx = engine.findPortByName (d.portName, false); idx >= 0)
                    dests.push_back ({ idx, d.clockOffsetMs });
        engine.setClockDestinations (std::move (dests));
    }

    void AppCore::sessionChanged (bool rebuild)
    {
        if (rebuild) rebuildRouting();
        engine.setClockSendWhileStopped (session.clockWhileStopped);
        saveCountdown = 30;   // save about one second after the last change
        sendChangeMessage();
    }

    void AppCore::selectSong (int index)
    {
        if (session.songs.empty()) return;
        index = juce::jlimit (0, (int) session.songs.size() - 1, index);
        session.currentSong = index;
        const auto& song = session.song();

        engine.setTempo (song.bpm);

        int sent = 0;
        for (const auto& pc : song.programs)
        {
            const int port = engine.findPortByName (pc.portName, false);
            if (port < 0) continue;
            if (pc.bankMsb >= 0) engine.sendTo (port, juce::MidiMessage::controllerEvent (pc.channel, 0, pc.bankMsb));
            if (pc.bankLsb >= 0) engine.sendTo (port, juce::MidiMessage::controllerEvent (pc.channel, 32, pc.bankLsb));
            if (engine.sendTo (port, juce::MidiMessage::programChange (pc.channel, pc.program))) ++sent;
        }
        sessionChanged (true);
        if (onNotice) onNotice (juce::String (index + 1) + " · " + song.name + " · " + juce::String (song.bpm, 1) + " BPM"
                                + (sent > 0 ? juce::String::fromUTF8 (" · ") + juce::String (sent) + " program changes" : juce::String()));
    }

    void AppCore::setSongTempo (double bpm)
    {
        bpm = juce::jlimit (20.0, 300.0, bpm);
        session.song().bpm = bpm;
        engine.setTempo (bpm);
        sessionChanged (false);
    }

    void AppCore::tapTempo()
    {
        const double bpm = tap.tap (nowMs());
        if (bpm > 0) setSongTempo (std::round (bpm * 10.0) / 10.0);
    }

    void AppCore::startStop()
    {
        if (engine.isTransportRunning()) engine.stopTransport();
        else engine.startTransport();
        sendChangeMessage();
    }

    void AppCore::stopAll()
    {
        engine.stopTransport();
        sendChangeMessage();
    }

    int AppCore::panic()
    {
        const int n = engine.sendPanic();
        if (onNotice) onNotice (n > 0 ? "Panic sent to every output" : "Panic: no output is open");
        return n;
    }

    void AppCore::setKeepAwake (bool b)
    {
        session.keepAwake = b;
        platform::setKeepAwake (b);
    }

    void AppCore::performAction (Action a, const juce::String& param)
    {
        switch (a)
        {
            case Action::nextSong:     nextSong(); break;
            case Action::previousSong: previousSong(); break;
            case Action::startStop:    startStop(); break;
            case Action::stopAll:      stopAll(); break;
            case Action::panic:        panic(); break;
            case Action::tapTempo:     tapTempo(); break;
            case Action::muteDevice:
            {
                auto& d = session.device (param);
                d.muted = ! d.muted;
                if (d.muted)
                    if (auto idx = engine.findPortByName (param, false); idx >= 0)
                        for (int ch = 1; ch <= 16; ++ch) engine.sendTo (idx, juce::MidiMessage::allNotesOff (ch));
                sessionChanged (true);
                break;
            }
        }
    }

    // ---------------------------------------------------------------------------------------

    void AppCore::beginLearn (std::function<void (int, bool, int, int)> cb)
    {
        learnCallback = std::move (cb);
        sendChangeMessage();
    }

    void AppCore::handleLiveControls (const MidiEvent& e)
    {
        if (e.direction != Direction::in || e.size < 3 || ! e.isChannelMessage()) return;
        const int type = e.status() & 0xF0, ch = e.channel(), num = e.bytes[1], val = e.bytes[2];
        const bool noteOn = type == 0x90 && val > 0;
        bool ccRise = false;
        if (type == 0xB0)
        {
            auto& last = lastCc[(size_t) ch - 1][(size_t) num];
            ccRise = val >= 64 && last < 64;
            last = (uint8_t) val;
        }

        if (learnCallback != nullptr && (noteOn || type == 0xB0))
        {
            auto cb = std::move (learnCallback);
            learnCallback = nullptr;
            cb (e.port, noteOn, ch, num);
            sendChangeMessage();
            return;
        }

        if (! noteOn && ! ccRise) return;
        const auto name = portName (e.port);
        for (const auto& c : session.controls)
        {
            if (c.srcPort.isNotEmpty() && c.srcPort != name) continue;
            if (c.channel != 0 && c.channel != ch) continue;
            if (c.number != num) continue;
            if (c.isNote != noteOn) continue;
            performAction (c.action, c.param);
            break;
        }
    }

   #if MIDIDOC_SELFTEST
    // Test builds only: synthetic traffic so the UI can be checked on a machine without MIDI hardware.
    static void selfTestFeed (std::vector<MidiEvent>& out, double now)
    {
        static double next = 0; static int step = 0;
        if (next <= 0.0) next = now;
        while (next < now)
        {
            const int i = step++;
            std::vector<uint8_t> b;
            switch (i % 9)
            {
                case 0: b = { 0x90, (uint8_t) (64 + (i / 9) % 5), 100 }; break;
                case 1: b = { 0xB0, 1, (uint8_t) ((i * 7) % 128) }; break;
                case 2: b = { 0x80, (uint8_t) (64 + (i / 9) % 5), 0 }; break;
                case 3: b = { 0x90, 43, 110 }; break;
                case 4: b = { 0x80, 43, 0 }; break;
                case 5: b = { 0xE0, 0x00, 0x48 }; break;
                case 6: b = { 0x99, 36, 127 }; break;
                case 7: b = { 0x89, 36, 0 }; break;
                default: b = { 0x90, 76, 120 }; break;   // stays down: shows a pressed key and a held-note warning
            }
            out.push_back (MidiEvent::make (next, 0, b.data(), (uint32_t) b.size()));
            next += 90.0;
        }
    }
   #endif

    void AppCore::timerCallback()
    {
        now = nowMs();
        std::vector<MidiEvent> incoming;
        engine.drain (incoming);
       #if MIDIDOC_SELFTEST
        selfTestFeed (incoming, now);
       #endif

        for (const auto& e : incoming)
        {
            log.add (e);
            stuckNotes.process (e);
            const auto st = e.status();
            if (st == 0xF8 || st == 0xFA || st == 0xFB || st == 0xFC) clocks[e.port].process (e);
            if (e.isChannelMessage())
            {
                channelActivity[(size_t) e.channel() - 1] = e.timeMs;
                const int type = st & 0xF0;
                if (e.size >= 3 && (type == 0x90 || type == 0x80))
                {
                    auto& k = keysDown[e.bytes[1]];
                    if (type == 0x90 && e.bytes[2] > 0) ++k; else if (k > 0) --k;
                }
                if (type == 0xB0 && e.size >= 3 && (e.bytes[1] == 123 || e.bytes[1] == 120)) keysDown.fill (0);
            }
            handleLiveControls (e);
        }

        if (onEvents) onEvents (incoming);
        ports = engine.getPorts();

        if (saveCountdown > 0 && --saveCountdown == 0)
        {
            if (! session.save (sessionFile()) && onNotice)
                onNotice ("Could not save the setlist to " + sessionFile().getFullPathName());
        }
    }

    // ---------------------------------------------------------------------------------------

    juce::String AppCore::portName (int index) const
    {
        for (const auto& p : ports) if (p.index == index) return p.name;
        return "Port " + juce::String (index);
    }

    juce::StringArray AppCore::inputNames() const
    {
        juce::StringArray a;
        for (const auto& p : ports) if (p.isInput && p.online) a.addIfNotAlreadyThere (p.name);
        return a;
    }

    juce::StringArray AppCore::outputNames() const
    {
        juce::StringArray a;
        for (const auto& p : ports) if (! p.isInput && p.online) a.addIfNotAlreadyThere (p.name);
        for (const auto& d : session.devices) a.addIfNotAlreadyThere (d.portName);
        return a;
    }

    bool AppCore::isOutputOnline (const juce::String& name) const
    {
        for (const auto& p : ports) if (! p.isInput && p.name == name) return p.online && p.open;
        return false;
    }

    std::vector<juce::String> AppCore::lostDevices() const
    {
        std::vector<juce::String> lost;
        for (const auto& name : seenOnline)
            for (const auto& p : ports)
                if (! p.isInput && p.name == name && ! p.online)   // unplugged, not just switched off
                    lost.push_back (name);
        return lost;
    }

    int AppCore::heldNoteWarnings() const { return (int) stuckNotes.heldLongerThan (now, 4000.0).size(); }

    bool AppCore::exportSetlist (const juce::File& f) { return session.save (f); }

    bool AppCore::importSetlist (const juce::File& f, juce::String& error)
    {
        Session s;
        if (! Session::load (f, s, error)) return false;
        session = std::move (s);
        setKeepAwake (session.keepAwake);
        selectSong (session.currentSong);
        return true;
    }
}
