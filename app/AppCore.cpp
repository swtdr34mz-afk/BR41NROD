#include "AppCore.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include "Platform.h"
#include "HttpLite.h"

namespace swtd::br41nrod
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
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TR ("Setlist could not be read"),
                TR ("BR41NROD started with an empty setlist. A copy of the old file was kept next to it.") + "\n\n" + error);
        }

       #if BR41NROD_SELFTEST
        demo = juce::SystemStats::getEnvironmentVariable ("BR41NROD_DEMO", {}).isNotEmpty();
       #endif
        engine.onPortsChanged = [this] { portsChanged(); };
        engine.refreshPorts();
        ports = engine.getPorts();
       #if BR41NROD_SELFTEST
        if (demo) demoPatchPorts();
       #endif
        for (const auto& p : ports) if (p.online && ! p.isInput) seenOnline.insert (p.name);

        setKeepAwake (session.keepAwake);
        engine.setClockSendWhileStopped (session.clockWhileStopped);
        engine.setTempo (session.song().bpm);
        applyGroove();
        rebuildRouting();

        recorder.songChanged (session.currentSong, session.song().name, session.song().bpm);
        recorder.setEnabled (settings.getBoolValue ("recordShow", true));
        recorder.onSaved = [this] (const juce::File& f)
        {
            if (onNotice) onNotice (TRF ("Recorded: {0}", f.getFileName()));
        };

        remote.onCommand = [this] (const juce::String& a, double v) { handleRemote (a, v); };
        if (settings.getBoolValue ("phoneRemote", false)) setPhoneRemote (true);
        startTimerHz (30);
    }

    AppCore::~AppCore()
    {
        stopTimer();
        remote.stop();
        recorder.finish();
        session.save (sessionFile());
        platform::setKeepAwake (false);
    }

    juce::File AppCore::sessionFile() const
    {
        return settings.getFile().getSiblingFile ("BR41NROD Setlist.json");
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
        std::array<bool, ArpBank::numSlots> arpInUse {};

        for (size_t zi = 0; zi < song.zones.size(); ++zi)
        {
            const auto& z = song.zones[zi];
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
            r.chord = z.chord;
            if (z.arp.mode != ArpMode::off && zi < (size_t) ArpBank::numSlots)
            {
                // The arp needs a fixed channel: the zone's, else the device's own channel.
                int ch = z.dstChannel;
                if (ch == 0) if (auto* d = session.findDevice (z.dstPort)) ch = d->channel;
                r.arpSlot = (int) zi;
                arpInUse[zi] = true;
                engine.configureArp ((int) zi, z.arp, r.dstPort, juce::jlimit (1, 16, ch == 0 ? 1 : ch) - 1);
            }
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
        engine.disableArpsExcept (arpInUse);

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

        recorder.songChanged (index, song.name, song.bpm);
        engine.setTempo (song.bpm);
        applyGroove();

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
        if (onNotice) onNotice (juce::String (index + 1) + juce::String::fromUTF8 (" · ") + song.name + juce::String::fromUTF8 (" · ") + juce::String (song.bpm, 1) + " " + TR ("BPM")
                                + (sent > 0 ? juce::String::fromUTF8 (" · ") + TRN (sent, "{0} program change", "{0} program changes") : juce::String()));
    }

    void AppCore::setSongTempo (double bpm)
    {
        bpm = juce::jlimit (20.0, 300.0, bpm);
        session.song().bpm = bpm;
        engine.setTempo (bpm);
        recorder.tempoChanged (bpm, nowMs());
        sessionChanged (false);
    }

    void AppCore::setPhoneRemote (bool on)
    {
        settings.setValue ("phoneRemote", on);
        if (! on) { remote.stop(); sendChangeMessage(); return; }

        auto key = settings.getValue ("remoteKey");
        if (key.length() != 6) { key = RemoteServer::makeKey(); settings.setValue ("remoteKey", key); }
        if (! remote.start (4141, key))
        {
            settings.setValue ("phoneRemote", false);
            if (onNotice) onNotice (TR ("Phone remote could not start: no free network port (4141-4150)"));
        }
        else
        {
            remote.setState (remoteState());
            if (remote.address().isEmpty() && onNotice)
                onNotice (TR ("Phone remote is on, but this computer is not on a network yet. Join a Wi-Fi or your phone's hotspot."));
        }
        sendChangeMessage();
    }

    void AppCore::newPhoneKey()
    {
        settings.setValue ("remoteKey", RemoteServer::makeKey());
        if (remote.isRunning()) setPhoneRemote (true);
        if (onNotice) onNotice (TR ("New phone link created. Phones need to scan the new QR code."));
    }

    void AppCore::handleRemote (const juce::String& a, double v)
    {
        if (a == "next") nextSong();
        else if (a == "prev") previousSong();
        else if (a == "startstop") startStop();
        else if (a == "tap") tapTempo();
        else if (a == "bpm") setSongTempo (std::round ((engine.getTempo() + juce::jlimit (-10.0, 10.0, v)) * 10.0) / 10.0);
        else if (a == "nudge") engine.nudgeClock (juce::jlimit (-50.0, 50.0, v));
        else if (a == "panic") { panic(); if (onNotice) onNotice (TR ("Panic from the phone remote")); }
        else if (a == "song") selectSong ((int) v);
        remote.setState (remoteState());
        sendChangeMessage();
    }

    juce::String AppCore::remoteState() const
    {
        auto q = [] (const juce::String& t) { return "\"" + juce::String (jsonEscape (t.toStdString())) + "\""; };
        const auto ticks = engine.ticksSinceStart();
        const auto bb = barBeatFromTicks (ticks);
        const int i = session.currentSong;
        juce::String songs;
        for (size_t k = 0; k < session.songs.size(); ++k) songs << (k ? "," : "") << q (session.songs[k].name);
        juce::String lost;
        auto lostList = lostDevices();
       #if BR41NROD_SELFTEST
        for (const auto& d : demoLost) lostList.push_back (d);
       #endif
        for (size_t k = 0; k < lostList.size(); ++k) lost << (k ? "," : "") << q (lostList[k]);

        juce::String j;
        j << "{\"song\":" << q (session.song().name)
          << ",\"index\":" << i << ",\"count\":" << (int) session.songs.size()
          << ",\"next\":" << (i + 1 < (int) session.songs.size() ? q (session.songs[(size_t) i + 1].name) : juce::String ("\"\""))
          << ",\"bpm\":" << juce::String (engine.getTempo(), 1)
          << ",\"running\":" << (engine.isTransportRunning() ? "true" : "false")
          << ",\"beat\":" << (ticks >= 0 ? bb.beat : 0) << ",\"bar\":" << (ticks >= 0 ? (int) bb.bar : 0)
          << ",\"rec\":" << (recorder.isTaking() ? "true" : "false")
          << ",\"lang\":\"" << lang::code() << "\""
          << ",\"lost\":[" << lost << "],\"songs\":[" << songs << "]}";
        return j;
    }

    Groove AppCore::makeGroove (const GrooveSettings& g)
    {
        switch (g.mode)
        {
            case GrooveSettings::shuffle8:  return Groove::shuffle (8, g.swing);
            case GrooveSettings::shuffle16: return Groove::shuffle (16, g.swing);
            case GrooveSettings::feel:
            {
                Groove x;
                x.offsets = g.offsets;
                x.amount = (float) g.amount / 100.0f;
                return x;
            }
            default: return {};
        }
    }

    juce::String AppCore::grooveLabel (const GrooveSettings& g)
    {
        switch (g.mode)
        {
            case GrooveSettings::shuffle8:  return TRF ("Shuffle 8th {0} %", g.swing);
            case GrooveSettings::shuffle16: return TRF ("Shuffle 16th {0} %", g.swing);
            case GrooveSettings::feel:      return TRF ("Feel: {0} {1} %", g.name, g.amount);
            default: return {};
        }
    }

    void AppCore::applyGroove()
    {
        engine.setGroove (makeGroove (session.song().groove));
    }

    bool AppCore::loadGroove (const juce::File& f, juce::String& message)
    {
        GrooveResult r;
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext == ".mid" || ext == ".midi" || ext == ".smf")
        {
            juce::MemoryBlock mb;
            if (! f.loadFileAsData (mb)) { message = TR ("Could not read the file"); return false; }
            std::vector<uint8_t> bytes ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
            r = grooveFromMidiFile (bytes);
        }
        else
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
            if (reader == nullptr) { message = TR ("This is neither a MIDI file nor an audio file BR41NROD can read"); return false; }
            const auto n = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
            juce::AudioBuffer<float> buf ((int) reader->numChannels, n);
            reader->read (&buf, 0, n, 0, true, true);
            std::vector<float> mono ((size_t) n, 0.0f);
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                for (int i = 0; i < n; ++i) mono[(size_t) i] += buf.getSample (ch, i) / (float) buf.getNumChannels();
            const auto hits = detectHits (mono.data(), n, reader->sampleRate);
            r = grooveFromHits (hits, n / reader->sampleRate);
        }
        if (! r.ok) { message = TR (r.message.c_str()); return false; }

        auto& g = session.song().groove;
        g.mode = GrooveSettings::feel;
        g.name = f.getFileNameWithoutExtension().substring (0, 24);
        g.offsets = r.groove.offsets;
        if (g.amount <= 0) g.amount = 100;
        applyGroove();
        sessionChanged (false);
        message = TRF ("Groove \"{0}\": {1} bars at {2} BPM, {3} hits", g.name, r.bars, juce::String (r.bpm, 1), r.hits);
        return true;
    }

    void AppCore::setRecording (bool b)
    {
        recorder.setEnabled (b);
        settings.setValue ("recordShow", b);
        if (onNotice) onNotice (b ? TR ("Show recorder on: every song you play is saved as a MIDI file")
                                  : TR ("Show recorder off"));
        sendChangeMessage();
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
        if (onNotice) onNotice (n > 0 ? TR ("Panic sent to every output") : TR ("Panic: no output is open"));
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

   #if BR41NROD_SELFTEST
    // Test builds only: a short musical loop on the simulated KeyStep (port 60), D minor,
    // so pressed keys, zones and activity LEDs move like in a real set.
    namespace
    {
        constexpr uint16_t demoKeyStep = 60;
        struct Step { double at; uint8_t note, vel; double len; };
        const Step loop[] = {
            { 0.0, 38, 90, 2.3 }, { 0.0, 62, 70, 0.55 }, { 0.6, 65, 74, 0.55 }, { 1.2, 69, 78, 0.55 }, { 1.8, 74, 112, 0.9 },
            { 2.4, 46, 88, 2.3 }, { 2.4, 70, 72, 0.55 }, { 3.0, 69, 70, 0.55 }, { 3.6, 65, 76, 0.55 }, { 4.2, 77, 118, 0.9 },
            { 4.8, 41, 90, 2.3 }, { 4.8, 69, 70, 0.55 }, { 5.4, 72, 74, 0.55 }, { 6.0, 76, 80, 0.55 }, { 6.6, 81, 116, 0.9 },
            { 7.2, 45, 92, 2.3 }, { 7.2, 73, 72, 0.55 }, { 7.8, 76, 74, 0.55 }, { 8.4, 69, 78, 0.55 }, { 9.0, 64, 70, 0.9 } };
        constexpr double loopLen = 9.6;
    }

    static void selfTestFeed (std::vector<MidiEvent>& out, double now)
    {
        static double start = 0, last = 0;
        if (start <= 0.0) { start = now; last = now; }
        auto emit = [&] (double tAbs, uint8_t st, uint8_t d1, uint8_t d2)
        {
            if (tAbs > last && tAbs <= now)
            {
                const uint8_t b[3] = { st, d1, d2 };
                out.push_back (MidiEvent::make (tAbs, demoKeyStep, b, 3));
            }
        };
        const int firstCycle = (int) std::floor ((last - start) / (loopLen * 1000.0)) - 1;
        const int lastCycle = (int) std::floor ((now - start) / (loopLen * 1000.0));
        for (int c = juce::jmax (0, firstCycle); c <= lastCycle; ++c)
        {
            const double base = start + c * loopLen * 1000.0;
            for (const auto& st : loop)
            {
                emit (base + st.at * 1000.0, 0x90, st.note, st.vel);
                emit (base + (st.at + st.len) * 1000.0, 0x80, st.note, 0);
            }
            for (int k = 0; k < 24; ++k)   // slow mod-wheel swell
                emit (base + 4800.0 + k * 100.0, 0xB0, 1, (uint8_t) (k < 12 ? k * 9 : (23 - k) * 9));
        }
        std::stable_sort (out.begin(), out.end(), [] (const MidiEvent& x, const MidiEvent& y) { return x.timeMs < y.timeMs; });
        last = now;
    }

    void AppCore::demoPatchPorts()
    {
        auto add = [this] (int index, const juce::String& name, bool isInput)
        {
            MidiEngine::PortView v;
            v.index = index; v.name = name; v.identifier = "demo-" + name; v.isInput = isInput;
            v.online = v.open = demoLost.count (name) == 0;
            v.enabled = true;
            v.lastActivityMs = demoActivity[name];
            ports.push_back (v);
        };
        add (demoKeyStep, "KeyStep 37", true);
        add (61, "FM-1", false);
        add (62, "MPC XL", false);
        add (63, "Digitakt II", false);
        for (auto n : { "FM-1", "MPC XL", "Digitakt II" }) seenOnline.insert (n);
    }
   #endif

    void AppCore::timerCallback()
    {
        now = nowMs();
        std::vector<MidiEvent> incoming;
        engine.drain (incoming);
       #if BR41NROD_SELFTEST
        if (demo)
        {
            selfTestFeed (incoming, now);
            for (const auto& e : incoming)
            {
                if (e.port != demoKeyStep) continue;
                demoActivity["KeyStep 37"] = e.timeMs;
                if ((e.status() & 0xF0) == 0x90 || (e.status() & 0xF0) == 0xB0)
                    for (const auto& z : session.song().zones)
                        if ((e.status() & 0xF0) == 0xB0 || (e.bytes[1] >= z.lowNote && e.bytes[1] <= z.highNote && e.bytes[2] >= z.velMin))
                            if (demoLost.count (z.dstPort) == 0) demoActivity[z.dstPort] = e.timeMs;
            }
            const auto ticks = engine.ticksSinceStart();
            if (ticks >= 0 && ticks % 24 < 3)
                for (const auto& d : session.devices)
                    if (d.clockOn && demoLost.count (d.portName) == 0) demoActivity[d.portName] = now;
        }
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
            if (recorder.isEnabled() && e.isChannelMessage())
                recorder.feed (e, portName (e.port), engine.barStartBefore (e.timeMs));
        }
        recorder.tick (now);

        if (onEvents) onEvents (incoming);
        for (auto& listener : eventTaps) listener (incoming);
        if (remote.isRunning() && --remoteCountdown <= 0) { remoteCountdown = 3; remote.setState (remoteState()); }
        ports = engine.getPorts();
       #if BR41NROD_SELFTEST
        if (demo) demoPatchPorts();
       #endif

        if (saveCountdown > 0 && --saveCountdown == 0)
        {
            if (! session.save (sessionFile()) && onNotice)
                onNotice (TRF ("Could not save the setlist to {0}", sessionFile().getFullPathName()));
        }

        if (--sync0pCountdown <= 0) { sync0pCountdown = 30; checkSync0p(); }
    }

    // SYNC0P (SWTD AUDIO) measures how late every device plays and leaves the clock offsets in
    // "SYNC0P Offsets.json" in our settings folder. Each hand-over is taken over once (also when
    // it was written while BR41NROD was closed), then confirmed in "SYNC0P Offsets.applied.json".
    void AppCore::checkSync0p()
    {
        const auto folder = settings.getFile().getParentDirectory();
        const auto file = folder.getChildFile ("SYNC0P Offsets.json");
        if (! file.existsAsFile()) return;
        const auto modified = file.getLastModificationTime();
        if (modified == sync0pSeen) return;
        sync0pSeen = modified;

        const auto v = juce::JSON::parse (file.loadFileAsString());
        if (v.getProperty ("format", {}).toString() != "swtd-sync0p-offsets" || (int) v.getProperty ("version", 0) > 1) return;
        const auto id = v.getProperty ("id", {}).toString();
        if (id.isEmpty() || id == settings.getValue ("sync0pApplied")) return;

        int count = 0;
        if (auto* list = v.getProperty ("devices", {}).getArray())
            for (const auto& d : *list)
            {
                const auto port = d.getProperty ("port", {}).toString();
                if (port.isEmpty()) continue;
                const bool known = session.findDevice (port) != nullptr;
                auto& dev = session.device (port);
                if (! known)   // a device the rig has not seen yet: take over what SYNC0P knows about it
                {
                    const auto role = d.getProperty ("role", {}).toString();
                    if (role == "Synth" || role == "Drum machine" || role == "Sequencer") dev.role = role;
                    dev.clockOn = (bool) d.getProperty ("clock", false);
                    dev.channel = juce::jlimit (1, 16, (int) d.getProperty ("channel", 1));
                }
                dev.clockOffsetMs = juce::jlimit (-50.0, 50.0, (double) d.getProperty ("offsetMs", 0.0));
                ++count;
            }
        settings.setValue ("sync0pApplied", id);
        settings.saveIfNeeded();
        sessionChanged (true);

        auto* ack = new juce::DynamicObject();
        ack->setProperty ("id", id);
        ack->setProperty ("applied", juce::Time::getCurrentTime().toISO8601 (true));
        ack->setProperty ("devices", count);
        folder.getChildFile ("SYNC0P Offsets.applied.json").replaceWithText (juce::JSON::toString (juce::var (ack)));
        if (onNotice) onNotice (TRN (count, "Clock offsets from SYNC0P set for {0} device", "Clock offsets from SYNC0P set for {0} devices"));
    }

    // ---------------------------------------------------------------------------------------

    juce::String AppCore::portName (int index) const
    {
        for (const auto& p : ports) if (p.index == index) return p.name;
        return TRF ("Port {0}", index);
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
