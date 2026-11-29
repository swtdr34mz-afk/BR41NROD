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
            d.role = s != nullptr ? s->role : juce::String ("Synth");   // stored in English, translated for display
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
        std::vector<DeviceCheck::Note> chNotes;
        auto addNote = [&chNotes] (const juce::String& t, bool warn)
        {
            for (const auto& n : chNotes) if (n.text == t) return;
            chNotes.push_back ({ t, warn, false });
        };
        int uses = 0;
        for (size_t si = 0; si < core.session.songs.size(); ++si)
        {
            const auto& song = core.session.songs[si];
            const auto songLabel = TRF ("song {0}", (int) si + 1);
            for (const auto& z : song.zones)
            {
                if (z.dstPort != d.name) continue;
                ++uses;
                if (z.dstChannel > 0 && z.dstChannel != d.channel)
                    addNote (TRF ("Zone \"{0}\" ({1}) plays on ch {2}, the device is set to ch {3}", z.name, songLabel, z.dstChannel, d.channel), true);
                else if (z.dstChannel == 0 && z.srcChannel > 0 && z.srcChannel != d.channel)
                    addNote (TRF ("Zone \"{0}\" ({1}) passes ch {2} through, the device listens on ch {3}", z.name, songLabel, z.srcChannel, d.channel), true);
            }
            for (const auto& pc : song.programs)
            {
                if (pc.portName != d.name) continue;
                ++uses;
                if (pc.channel != d.channel)
                    addNote (TRF ("Program change in {0} goes to ch {1}, the device is set to ch {2}", songLabel, pc.channel, d.channel), true);
            }
        }

        const auto* s = core.session.findDevice (d.name);
        const bool clockOn = s != nullptr && s->clockOn;
        if (clockOn) ++uses;

        if (! chNotes.empty()) { d.channelLevel = Level::warn; d.channelText = TRN ((int) chNotes.size(), "{0} mismatch", "{0} mismatches"); }
        else if (uses == 0) { d.channelLevel = Level::info; d.channelText = TR ("Not used in this setlist"); }
        else { d.channelLevel = Level::ok; d.channelText = TRF ("Ch {0} everywhere", d.channel); }

        // Clock
        juce::String otherClock;
        for (const auto& [port, a] : core.clocks)
            if (a.isReceiving (core.now)) { otherClock = core.portName (port); break; }

        const bool wantsClock = d.role == "Drum machine" || d.role == "Sequencer";
        if (clockOn && otherClock.isNotEmpty())
        {
            d.clock = Level::warn;
            d.clockText = TR ("Two clocks");
            addNote (TRF ("A second clock is coming in from {0}. Turn its clock output off, BR41NROD is the master.", otherClock), true);
        }
        else if (clockOn)
        {
            d.clock = Level::ok;
            const auto off = s->clockOffsetMs;
            d.clockText = TR ("Master clock") + (std::abs (off) > 0.01 ? " " + juce::String (off > 0 ? "+" : "") + juce::String (off, std::abs (off - std::round (off)) < 0.05 ? 0 : 1) + " " + TR ("ms") : juce::String());
        }
        else if (wantsClock)
        {
            d.clock = Level::warn;
            d.clockText = TR ("No clock");
            addNote (TRF ("This {0} gets no clock and will not follow your tempo. Turn on Clock on its tile in the Rig tab.", TR (d.role.toRawUTF8()).toLowerCase()), true);
        }
        else { d.clock = Level::info; d.clockText = TR ("No clock (not needed)"); }

        // keep run-time notes (loop, replies), replace the static ones
        std::vector<DeviceCheck::Note> keep;
        for (const auto& n : d.notes) if (n.fromRun) keep.push_back (n);
        keep.insert (keep.end(), chNotes.begin(), chNotes.end());
        d.notes = std::move (keep);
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
        d.sound = Level::unknown; d.soundText = {}; d.heard = 0; d.askHeard = false;
        dropRunNotes (d);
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
            d.answerText = TR ("Asking…");
            if (onChange) onChange();
            return;
        }
       #endif

        if (d.connected != Level::ok || testPort < 0)
        {
            d.connected = Level::bad;
            d.answers = Level::unknown; d.answerText = TR ("Not connected");
            d.sound = Level::bad; d.soundText = TR ("Not connected");
            finishDevice();
            return;
        }

        // Identity Request to everyone on this port (device ID 7F)
        const uint8_t idReq[] = { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };
        core.engine.sendTo (testPort, juce::MidiMessage (idReq, (int) sizeof idReq));
        d.answerText = TR ("Asking…");
        if (onChange) onChange();
    }

    void Soundcheck::dropRunNotes (DeviceCheck& d)
    {
        d.notes.erase (std::remove_if (d.notes.begin(), d.notes.end(), [] (const DeviceCheck::Note& n) { return n.fromRun; }), d.notes.end());
    }

    void Soundcheck::sendTestNotes()
    {
        auto& d = devices[(size_t) current];
        const auto* s = core.session.findDevice (d.name);
        if (s != nullptr && s->muted) { d.sound = Level::info; d.soundText = TR ("Muted, not tested"); return; }
        if (d.role == "Sequencer") { d.sound = Level::info; d.soundText = TR ("Sequencer, not tested"); return; }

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
        d.soundText = TRF ("Playing on ch {0}", testChannel);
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
                d.notes.push_back ({ TRF ("Replies on input \"{0}\" (that is where its keys and knobs come in)", replyInput), false, true });
            }
            else
            {
                d.answers = Level::info;
                d.answerText = TR ("No reply (normal for many synths)");
            }
            if (sawEcho)
            {
                d.answers = Level::warn;
                d.notes.insert (d.notes.begin(), { TRF ("MIDI loop: what BR41NROD sends to this device comes straight back on \"{0}\". Switch off MIDI Thru/Echo on the device or don't route that input back to it.", echoInput), true, true });
            }
            phase = 1;
            phaseStart = t;
            sendTestNotes();
            if (onChange) onChange();
        }
        else if (phase == 1 && t - phaseStart > 1000.0)
        {
            if (sawNoteEcho && ! sawEcho)
                d.notes.insert (d.notes.begin(), { TRF ("Echo: the test notes came back on \"{0}\" (Local/Thru echo). If a zone listens to that input, notes double up.", echoInput), true, true });
            if (d.sound == Level::unknown) { d.sound = Level::info; d.soundText = TR ("Did you hear it?"); d.askHeard = true; }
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
        d.askHeard = false;
        d.sound = heard ? Level::ok : Level::bad;
        d.soundText = heard ? TR ("Heard it") : TRF ("Silent on ch {0} - check its MIDI channel and audio cable", d.channel);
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
            ShowItem it { TR ("Rig connected"), TRF ("{0} of {1} devices online", online, total), Level::ok };
            if (total == 0) { it.level = Level::bad; it.detail = TR ("No MIDI devices found. Plug in your interface or synths."); }
            else if (! lost.empty()) { it.level = Level::bad; it.detail = TRF ("Lost during this session: {0}", juce::StringArray (lost.data(), (int) lost.size()).joinIntoString (", ")); }
            else if (online < total) it.level = Level::warn;
            items.push_back (it);
        }
        items.push_back ({ TR ("Computer stays awake"), core.session.keepAwake ? TR ("No sleep, no screen saver") : TR ("Turn on Keep awake (Rig tab)"),
                           core.session.keepAwake ? Level::ok : Level::warn });
        {
            auto b = platform::getBattery();
           #if BR41NROD_SELFTEST
            if (core.demo) { b.available = true; b.onPower = true; b.percent = 87; }
           #endif
            ShowItem it { TR ("Laptop power"), TR ("Desktop power"), Level::ok };
            if (b.available)
            {
                if (b.onPower) it.detail = TRF ("Plugged in ({0} %)", b.percent);
                else
                {
                    it.detail = TRF ("On battery: {0} %", b.percent);
                    it.level = b.percent < 30 ? Level::bad : (b.percent < 60 ? Level::warn : Level::info);
                }
            }
            items.push_back (it);
        }
        {
            const int held = core.heldNoteWarnings();
            items.push_back ({ TR ("No hanging notes"), held == 0 ? TR ("All quiet") : TRN (held, "{0} note held for a long time (Monitor tab)", "{0} notes held for a long time (Monitor tab)"),
                               held == 0 ? Level::ok : Level::warn });
        }
        {
            juce::String otherClock;
            for (const auto& [port, a] : core.clocks) if (a.isReceiving (core.now)) { otherClock = core.portName (port); break; }
            bool anyClock = false;
            for (const auto& d : core.session.devices) anyClock = anyClock || d.clockOn;
            if (otherClock.isNotEmpty() && anyClock)
                items.push_back ({ TR ("One master clock"), TRF ("Second clock from {0}: turn it off there", otherClock), Level::warn });
            else
                items.push_back ({ TR ("One master clock"), anyClock ? TRF ("BR41NROD leads, {0} BPM", juce::String (core.engine.getTempo(), 1))
                                                               : TR ("No device gets clock"), anyClock ? Level::ok : Level::info });
        }
        {
            int withSetup = 0;
            for (const auto& s : core.session.songs) if (! s.zones.empty() || ! s.programs.empty()) ++withSetup;
            const int n = (int) core.session.songs.size();
            items.push_back ({ TR ("Setlist"), TRN (n, "{0} song", "{0} songs") + ", " + TRF ("{0} with zones or sounds", withSetup),
                               withSetup == 0 ? Level::info : Level::ok });
        }
        items.push_back ({ TR ("Show recorder"), core.recorder.isEnabled() ? TR ("On: every song is saved as MIDI") : TR ("Off (REC button in the header)"),
                           core.recorder.isEnabled() ? Level::ok : Level::info });
        {
            const int phones = core.remote.connectedPhones();
            items.push_back ({ TR ("Phone remote"), core.isPhoneRemoteOn() ? (phones > 0 ? TRN (phones, "{0} phone connected", "{0} phones connected")
                                                                                    : TR ("On, no phone connected yet"))
                                                                      : TR ("Off (optional)"),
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
