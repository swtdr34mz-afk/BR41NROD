#include "Soundcheck.h"

#include "Platform.h"

#include <algorithm>
#include <cstring>

namespace swtd::br41nrod
{
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    static Level worst (Level a, Level b) { return (int) a > (int) b ? a : b; }

    Level DeviceCheck::overall() const
    {
        Level l = Level::unknown;
        for (auto x : { connected, answers == Level::warn ? Level::warn : Level::unknown, sound, channelLevel, clock })
            l = worst (l, x);
        if (heard < 0) l = Level::bad;
        return l;
    }

    Soundcheck::Soundcheck (AppCore& c) : core (c)
    {
        core.eventTaps.push_back ([this] (const std::vector<MidiEvent>& e) { incoming (e); });
        refresh();
    }

    Soundcheck::~Soundcheck()
    {
        cancel();
        core.eventTaps.clear();
    }

    // ---- Static checks -------------------------------------------------------------------

    void Soundcheck::refresh()
    {
        const auto names = core.outputNames();
        std::vector<DeviceCheck> fresh;
        for (const auto& n : names)
        {
            DeviceCheck d;
            for (const auto& old : devices) if (old.name == n) d = old;   // keep results of earlier runs
            d.name = n;
            const auto* s = core.session.findDevice (n);
            d.inRig = s != nullptr;
            d.role = s != nullptr ? s->role : juce::String ("Synth");
            d.channel = s != nullptr ? s->channel : 1;
            analyse (d);
            fresh.push_back (d);
        }
        devices = std::move (fresh);
        if (onChange) onChange();
    }

    void Soundcheck::analyse (DeviceCheck& d) const
    {
        const bool online = core.isOutputOnline (d.name);
        if (! online) d.connected = Level::bad;
        else if (d.connected == Level::bad || d.connected == Level::unknown) d.connected = Level::ok;

        // Channel: zones and program changes that do not match the device's channel
        juce::StringArray chNotes;
        int uses = 0;
        for (size_t si = 0; si < core.session.songs.size(); ++si)
        {
            const auto& song = core.session.songs[si];
            const auto songLabel = "song " + juce::String ((int) si + 1);
            for (const auto& z : song.zones)
            {
                if (z.dstPort != d.name) continue;
                ++uses;
                if (z.dstChannel > 0 && z.dstChannel != d.channel)
                    chNotes.addIfNotAlreadyThere ("Zone \"" + z.name + "\" (" + songLabel + ") plays on ch " + juce::String (z.dstChannel)
                                                  + ", the device is set to ch " + juce::String (d.channel));
                else if (z.dstChannel == 0 && z.srcChannel > 0 && z.srcChannel != d.channel)
                    chNotes.addIfNotAlreadyThere ("Zone \"" + z.name + "\" (" + songLabel + ") passes ch " + juce::String (z.srcChannel)
                                                  + " through, the device listens on ch " + juce::String (d.channel));
            }
            for (const auto& pc : song.programs)
            {
                if (pc.portName != d.name) continue;
                ++uses;
                if (pc.channel != d.channel)
                    chNotes.addIfNotAlreadyThere ("Program change in " + songLabel + " goes to ch " + juce::String (pc.channel)
                                                  + ", the device is set to ch " + juce::String (d.channel));
            }
        }

        const auto* s = core.session.findDevice (d.name);
        const bool clockOn = s != nullptr && s->clockOn;
        if (clockOn) ++uses;

        if (! chNotes.isEmpty()) { d.channelLevel = Level::warn; d.channelText = juce::String (chNotes.size()) + (chNotes.size() == 1 ? " mismatch" : " mismatches"); }
        else if (uses == 0) { d.channelLevel = Level::info; d.channelText = "Not used in this setlist"; }
        else { d.channelLevel = Level::ok; d.channelText = "Ch " + juce::String (d.channel) + " everywhere"; }

        // Clock
        juce::String otherClock;
        for (const auto& [port, a] : core.clocks)
            if (a.isReceiving (core.now)) { otherClock = core.portName (port); break; }

        const bool wantsClock = d.role == "Drum machine" || d.role == "Sequencer";
        if (clockOn && otherClock.isNotEmpty())
        {
            d.clock = Level::warn;
            d.clockText = "Two clocks";
            chNotes.add ("A second clock is coming in from " + otherClock + ". Turn its clock output off, BR41NROD is the master.");
        }
        else if (clockOn)
        {
            d.clock = Level::ok;
            const auto off = s->clockOffsetMs;
            d.clockText = "Master clock" + (std::abs (off) > 0.01 ? " " + juce::String (off > 0 ? "+" : "") + juce::String (off, 0) + " ms" : juce::String());
        }
        else if (wantsClock)
        {
            d.clock = Level::warn;
            d.clockText = "No clock";
            chNotes.add ("A " + d.role.toLowerCase() + " without clock will not follow your tempo. Turn on Clock on its tile in the Rig tab.");
        }
        else { d.clock = Level::info; d.clockText = "No clock (not needed)"; }

        // keep run-time notes (loop, replies), replace the static ones
        juce::StringArray keep;
        for (const auto& n : d.notes) if (n.startsWith ("MIDI loop") || n.startsWith ("Replies") || n.startsWith ("Echo")) keep.add (n);
        keep.addArray (chNotes);
        d.notes = keep;
    }

    // ---- Running ----------------------------------------------------------------------------

    void Soundcheck::runAll()
    {
        refresh();
        if (devices.empty()) return;
        runningAll = true;
        everRun = true;
        current = 0;
        startDevice();
        startTimerHz (60);
    }

    void Soundcheck::runOne (int i)
    {
        if (isRunning() || ! juce::isPositiveAndBelow (i, (int) devices.size())) return;
        runningAll = false;
        everRun = true;
        current = i;
        startDevice();
        startTimerHz (60);
    }

    void Soundcheck::cancel()
    {
        stopTimer();
        for (const auto& p : pending)   // never leave a test note hanging
            if (p.msg.isNoteOff()) core.engine.sendTo (p.port, p.msg);
        pending.clear();
        if (current >= 0 && current < (int) devices.size()) devices[(size_t) current].running = false;
        current = -1;
        if (onChange) onChange();
    }

    void Soundcheck::startDevice()
    {
        auto& d = devices[(size_t) current];
        d.running = true; d.done = false;
        d.answers = Level::unknown; d.answerText = {};
        d.sound = Level::unknown; d.soundText = {}; d.heard = 0;
        for (int k = d.notes.size(); --k >= 0;)
            if (d.notes[k].startsWith ("MIDI loop") || d.notes[k].startsWith ("Replies") || d.notes[k].startsWith ("Echo")) d.notes.remove (k);
        analyse (d);

        phase = 0;
        phaseStart = nowMs();
        sawEcho = sawNoteEcho = false;
        echoInput = replyInput = replyMaker = {};
        testPort = core.engine.findPortByName (d.name, false);
       #if BR41NROD_SELFTEST
        if (core.demo && d.connected == Level::ok)   // simulated rig: pretend the port exists
        {
            testPort = 9999;
            if (d.name == "MPC XL") { replyMaker = "Akai"; replyInput = "MPC XL"; }
            if (d.name == "Digitakt II") { replyMaker = "Elektron"; replyInput = "Digitakt II"; }
            d.answerText = juce::String::fromUTF8 ("Asking…");
            if (onChange) onChange();
            return;
        }
       #endif

        if (d.connected != Level::ok || testPort < 0)
        {
            d.connected = Level::bad;
            d.answers = Level::unknown; d.answerText = "Not connected";
            d.sound = Level::bad; d.soundText = "Not connected";
            finishDevice();
            return;
        }

        // Identity Request to everyone on this port (device ID 7F)
        const uint8_t idReq[] = { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };
        core.engine.sendTo (testPort, juce::MidiMessage (idReq, (int) sizeof idReq));
        d.answerText = juce::String::fromUTF8 ("Asking…");
        if (onChange) onChange();
    }

    void Soundcheck::sendTestNotes()
    {
        auto& d = devices[(size_t) current];
        const auto* s = core.session.findDevice (d.name);
        if (s != nullptr && s->muted) { d.sound = Level::info; d.soundText = "Muted, not tested"; return; }
        if (d.role == "Sequencer") { d.sound = Level::info; d.soundText = "Sequencer, not tested"; return; }

        testChannel = d.channel;
        const double t0 = nowMs();
        if (d.role == "Drum machine")
            testNotes = { 36, 38, 42 };       // kick, snare, closed hat on GM-style drum maps
        else
            testNotes = { 60, 64, 67 };       // C major, one note after another, then held together

        for (size_t i = 0; i < testNotes.size(); ++i)
        {
            const double on = t0 + 140.0 * (double) i;
            const double off = d.role == "Drum machine" ? on + 90.0 : t0 + 760.0;
            pending.push_back ({ on, testPort, juce::MidiMessage::noteOn (testChannel, testNotes[i], (juce::uint8) 96) });
            pending.push_back ({ off, testPort, juce::MidiMessage::noteOff (testChannel, testNotes[i]) });
        }
        d.sound = Level::unknown;
        d.soundText = "Playing on ch " + juce::String (testChannel);
    }

    void Soundcheck::incoming (const std::vector<MidiEvent>& events)
    {
        if (current < 0 || phase > 1) return;
        static const uint8_t idReq[] = { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };
        for (const auto& e : events)
        {
            const auto* b = e.bytes.data();
            const int n = e.storedSize();
            if (n == 6 && std::memcmp (b, idReq, 6) == 0)
            {
                sawEcho = true;
                echoInput = core.portName (e.port);
            }
            else if (const auto maker = identityReplyMaker (b, n); ! maker.empty() && replyMaker.isEmpty())
            {
                replyMaker = maker;
                replyInput = core.portName (e.port);
            }
            else if (phase == 1 && n >= 3 && (b[0] & 0xF0) == 0x90 && (b[0] & 0x0F) == testChannel - 1 && b[2] == 96
                     && std::find (testNotes.begin(), testNotes.end(), (int) b[1]) != testNotes.end())
            {
                sawNoteEcho = true;
                if (echoInput.isEmpty()) echoInput = core.portName (e.port);
            }
        }
    }

    void Soundcheck::timerCallback()
    {
        const double t = nowMs();

        for (size_t i = 0; i < pending.size();)
        {
            if (pending[i].at <= t) { core.engine.sendTo (pending[i].port, pending[i].msg); pending.erase (pending.begin() + (long) i); }
            else ++i;
        }

        if (current < 0) { if (pending.empty()) stopTimer(); return; }
        auto& d = devices[(size_t) current];

        if (phase == 0 && t - phaseStart > 700.0)
        {
            if (replyMaker.isNotEmpty())
            {
                d.answers = Level::ok;
                d.answerText = replyMaker;
                d.notes.add ("Replies on input \"" + replyInput + "\" (that is where its keys and knobs come in)");
            }
            else
            {
                d.answers = Level::info;
                d.answerText = "No reply (normal for many synths)";
            }
            if (sawEcho)
            {
                d.answers = Level::warn;
                d.notes.insert (0, "MIDI loop: what BR41NROD sends to this device comes straight back on \"" + echoInput
                                   + "\". Switch off MIDI Thru/Echo on the device or don't route that input back to it.");
            }
            phase = 1;
            phaseStart = t;
            sendTestNotes();
            if (onChange) onChange();
        }
        else if (phase == 1 && t - phaseStart > 1000.0)
        {
            if (sawNoteEcho && ! sawEcho)
                d.notes.insert (0, "Echo: the test notes came back on \"" + echoInput + "\" (Local/Thru echo). If a zone listens to that input, notes double up.");
            if (d.sound == Level::unknown) { d.sound = Level::info; d.soundText = "Did you hear it?"; }
            finishDevice();
        }
    }

    void Soundcheck::finishDevice()
    {
        auto& d = devices[(size_t) current];
        d.running = false;
        d.done = true;
        phase = 2;
        if (runningAll && current + 1 < (int) devices.size())
        {
            ++current;
            startDevice();
        }
        else
        {
            current = -1;
            runningAll = false;
            // the timer keeps going until the last note-offs are out
        }
        if (onChange) onChange();
    }

    void Soundcheck::setHeard (int i, bool heard)
    {
        if (! juce::isPositiveAndBelow (i, (int) devices.size())) return;
        auto& d = devices[(size_t) i];
        d.heard = heard ? 1 : -1;
        d.sound = heard ? Level::ok : Level::bad;
        d.soundText = heard ? juce::String ("Heard it") : "Silent on ch " + juce::String (d.channel) + " - check its MIDI channel and audio cable";
        if (onChange) onChange();
    }

    // ---- Show checklist ----------------------------------------------------------------------

    std::vector<ShowItem> Soundcheck::showChecklist() const
    {
        std::vector<ShowItem> items;

        {
            int online = 0, total = 0;
            for (const auto& n : core.outputNames()) { ++total; if (core.isOutputOnline (n)) ++online; }
            const auto lost = core.lostDevices();
            ShowItem it { "Rig connected", juce::String (online) + " of " + juce::String (total) + " devices online", Level::ok };
            if (total == 0) { it.level = Level::bad; it.detail = "No MIDI devices found. Plug in your interface or synths."; }
            else if (! lost.empty()) { it.level = Level::bad; it.detail = "Lost during this session: " + juce::StringArray (lost.data(), (int) lost.size()).joinIntoString (", "); }
            else if (online < total) it.level = Level::warn;
            items.push_back (it);
        }
        items.push_back ({ "Computer stays awake", core.session.keepAwake ? "No sleep, no screen saver" : "Turn on Keep awake (Rig tab)",
                           core.session.keepAwake ? Level::ok : Level::warn });
        {
            auto b = platform::getBattery();
           #if BR41NROD_SELFTEST
            if (core.demo) { b.available = true; b.onPower = true; b.percent = 87; }
           #endif
            ShowItem it { "Power", "Desktop power", Level::ok };
            if (b.available)
            {
                if (b.onPower) it.detail = "Plugged in (" + juce::String (b.percent) + " %)";
                else
                {
                    it.detail = "On battery: " + juce::String (b.percent) + " %";
                    it.level = b.percent < 30 ? Level::bad : (b.percent < 60 ? Level::warn : Level::info);
                }
            }
            items.push_back (it);
        }
        {
            const int held = core.heldNoteWarnings();
            items.push_back ({ "No hanging notes", held == 0 ? juce::String ("All quiet") : juce::String (held) + " notes held for a long time (Monitor tab)",
                               held == 0 ? Level::ok : Level::warn });
        }
        {
            juce::String otherClock;
            for (const auto& [port, a] : core.clocks) if (a.isReceiving (core.now)) { otherClock = core.portName (port); break; }
            bool anyClock = false;
            for (const auto& d : core.session.devices) anyClock = anyClock || d.clockOn;
            if (otherClock.isNotEmpty() && anyClock)
                items.push_back ({ "One master clock", "Second clock from " + otherClock + ": turn it off there", Level::warn });
            else
                items.push_back ({ "One master clock", anyClock ? juce::String ("BR41NROD leads, ") + juce::String (core.engine.getTempo(), 1) + " BPM"
                                                               : juce::String ("No device gets clock"), anyClock ? Level::ok : Level::info });
        }
        {
            int withSetup = 0;
            for (const auto& s : core.session.songs) if (! s.zones.empty() || ! s.programs.empty()) ++withSetup;
            const int n = (int) core.session.songs.size();
            items.push_back ({ "Setlist", juce::String (n) + (n == 1 ? " song" : " songs") + ", " + juce::String (withSetup) + " with zones or sounds",
                               withSetup == 0 ? Level::info : Level::ok });
        }
        items.push_back ({ "Show recorder", core.recorder.isEnabled() ? juce::String ("On: every song is saved as MIDI") : juce::String ("Off (REC button in the header)"),
                           core.recorder.isEnabled() ? Level::ok : Level::info });
        {
            const int phones = core.remote.connectedPhones();
            items.push_back ({ "Phone remote", core.isPhoneRemoteOn() ? (phones > 0 ? juce::String (phones) + (phones == 1 ? " phone connected" : " phones connected")
                                                                                    : juce::String ("On, no phone connected yet"))
                                                                      : juce::String ("Off (optional)"),
                               core.isPhoneRemoteOn() && phones > 0 ? Level::ok : Level::info });
        }
        return items;
    }

    int Soundcheck::problems() const
    {
        int n = 0;
        for (const auto& d : devices) if ((int) d.overall() >= (int) Level::warn) ++n;
        for (const auto& i : showChecklist()) if ((int) i.level >= (int) Level::warn) ++n;
        return n;
    }
}
