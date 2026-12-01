#include "Session.h"

#include "Describe.h"
#include "Lang.h"

namespace swtd::br41nrod
{
    juce::String actionName (Action a)
    {
        switch (a)
        {
            case Action::nextSong:     return TR ("Next song");
            case Action::previousSong: return TR ("Previous song");
            case Action::startStop:    return TR ("Start / stop");
            case Action::stopAll:      return TR ("Stop all");
            case Action::panic:        return TR ("Panic");
            case Action::tapTempo:     return TR ("Tap tempo");
            case Action::muteDevice:   return TR ("Mute device");
        }
        return {};
    }

    juce::String noteNameJ (int note, int middleCOctave) { return noteName (note, middleCOctave); }

    DeviceSettings& Session::device (const juce::String& portName)
    {
        for (auto& d : devices) if (d.portName == portName) return d;
        devices.push_back ({});
        devices.back().portName = portName;
        return devices.back();
    }

    const DeviceSettings* Session::findDevice (const juce::String& portName) const
    {
        for (auto& d : devices) if (d.portName == portName) return &d;
        return nullptr;
    }

    // ---------------------------------------------------------------------------------------

    namespace
    {
        juce::var obj() { return juce::var (new juce::DynamicObject()); }
        void set (juce::var& o, const char* key, const juce::var& v) { o.getDynamicObject()->setProperty (key, v); }
        juce::var get (const juce::var& o, const char* key) { return o.getProperty (key, {}); }
        int geti (const juce::var& o, const char* key, int def) { auto v = get (o, key); return v.isVoid() ? def : (int) v; }
        double getd (const juce::var& o, const char* key, double def) { auto v = get (o, key); return v.isVoid() ? def : (double) v; }
        bool getb (const juce::var& o, const char* key, bool def) { auto v = get (o, key); return v.isVoid() ? def : (bool) v; }
        juce::String gets (const juce::var& o, const char* key, const juce::String& def = {}) { auto v = get (o, key); return v.isVoid() ? def : v.toString(); }
        template <typename T, typename F> juce::var arr (const std::vector<T>& v, F f) { juce::Array<juce::var> a; for (auto& x : v) a.add (f (x)); return a; }
        template <typename T, typename F> std::vector<T> unarr (const juce::var& v, F f)
        {
            std::vector<T> out;
            if (auto* a = v.getArray()) for (auto& x : *a) out.push_back (f (x));
            return out;
        }
    }

    juce::var Session::toVar() const
    {
        auto root = obj();
        set (root, "format", "swtd.br41nrod.session");
        set (root, "version", 1);
        set (root, "setlistName", setlistName);
        set (root, "currentSong", currentSong);
        set (root, "clockWhileStopped", clockWhileStopped);
        set (root, "keepAwake", keepAwake);

        set (root, "devices", arr (devices, [] (const DeviceSettings& d)
        {
            auto o = obj();
            set (o, "port", d.portName); set (o, "role", d.role); set (o, "channel", d.channel);
            set (o, "clock", d.clockOn); set (o, "clockOffsetMs", d.clockOffsetMs); set (o, "muted", d.muted);
            return o;
        }));

        set (root, "songs", arr (songs, [] (const Song& s)
        {
            auto o = obj();
            set (o, "name", s.name); set (o, "bpm", s.bpm);
            if (s.groove.mode != GrooveSettings::straight)
            {
                auto g = obj();
                set (g, "mode", s.groove.mode); set (g, "swing", s.groove.swing); set (g, "amount", s.groove.amount);
                set (g, "name", s.groove.name);
                juce::Array<juce::var> offs;
                for (auto v : s.groove.offsets) offs.add (juce::var ((double) std::round (v * 1000.0f) / 1000.0));
                set (g, "offsets", juce::var (offs));
                set (o, "groove", g);
            }
            set (o, "programs", arr (s.programs, [] (const ProgramChange& p)
            {
                auto x = obj();
                set (x, "port", p.portName); set (x, "channel", p.channel); set (x, "program", p.program);
                set (x, "bankMsb", p.bankMsb); set (x, "bankLsb", p.bankLsb);
                return x;
            }));
            set (o, "zones", arr (s.zones, [] (const Zone& z)
            {
                auto x = obj();
                set (x, "name", z.name); set (x, "src", z.srcPort); set (x, "dst", z.dstPort);
                set (x, "srcChannel", z.srcChannel); set (x, "dstChannel", z.dstChannel);
                set (x, "low", z.lowNote); set (x, "high", z.highNote); set (x, "transpose", z.transpose);
                set (x, "velMin", z.velMin); set (x, "velMax", z.velMax); set (x, "velCurve", z.velCurve);
                set (x, "fixedVelocity", z.fixedVelocity); set (x, "pass", (int) z.passMask);
                set (x, "chord", z.chord);
                set (x, "arpMode", z.arp.mode); set (x, "arpRate", z.arp.rateTicks); set (x, "arpOctaves", z.arp.octaves);
                set (x, "arpGate", z.arp.gatePercent); set (x, "arpLatch", z.arp.latch);
                set (x, "ccMaps", arr (z.ccMaps, [] (const CcMap& m)
                {
                    auto c = obj(); set (c, "from", (int) m.from); set (c, "to", (int) m.to); return c;
                }));
                return x;
            }));
            return o;
        }));

        set (root, "controls", arr (controls, [] (const LiveControl& c)
        {
            auto o = obj();
            set (o, "src", c.srcPort); set (o, "isNote", c.isNote); set (o, "channel", c.channel);
            set (o, "number", c.number); set (o, "action", (int) c.action); set (o, "param", c.param);
            set (o, "block", c.block);
            return o;
        }));
        return root;
    }

    Session Session::fromVar (const juce::var& v)
    {
        Session s;
        s.setlistName = gets (v, "setlistName", "My set");
        s.clockWhileStopped = getb (v, "clockWhileStopped", true);
        s.keepAwake = getb (v, "keepAwake", true);

        s.devices = unarr<DeviceSettings> (get (v, "devices"), [] (const juce::var& o)
        {
            DeviceSettings d;
            d.portName = gets (o, "port"); d.role = gets (o, "role", "Synth");
            d.channel = juce::jlimit (1, 16, geti (o, "channel", 1));
            d.clockOn = getb (o, "clock", false);
            d.clockOffsetMs = juce::jlimit (-50.0, 50.0, getd (o, "clockOffsetMs", 0.0));
            d.muted = getb (o, "muted", false);
            return d;
        });

        s.songs = unarr<Song> (get (v, "songs"), [] (const juce::var& o)
        {
            Song song;
            song.name = gets (o, "name", "Song");
            song.bpm = juce::jlimit (20.0, 300.0, getd (o, "bpm", 120.0));
            if (auto g = get (o, "groove"); g.isObject())
            {
                song.groove.mode = juce::jlimit (0, 3, geti (g, "mode", 0));
                song.groove.swing = juce::jlimit (50, 75, geti (g, "swing", 58));
                song.groove.amount = juce::jlimit (0, 100, geti (g, "amount", 100));
                song.groove.name = gets (g, "name");
                if (auto* offs = get (g, "offsets").getArray())
                    for (int i = 0; i < juce::jmin (16, offs->size()); ++i)
                        song.groove.offsets[(size_t) i] = (float) juce::jlimit (-1.5, 1.5, (double) (*offs)[i]);
            }
            song.programs = unarr<ProgramChange> (get (o, "programs"), [] (const juce::var& x)
            {
                ProgramChange p;
                p.portName = gets (x, "port"); p.channel = juce::jlimit (1, 16, geti (x, "channel", 1));
                p.program = juce::jlimit (0, 127, geti (x, "program", 0));
                p.bankMsb = juce::jlimit (-1, 127, geti (x, "bankMsb", -1));
                p.bankLsb = juce::jlimit (-1, 127, geti (x, "bankLsb", -1));
                return p;
            });
            song.zones = unarr<Zone> (get (o, "zones"), [] (const juce::var& x)
            {
                Zone z;
                z.name = gets (x, "name", "Zone"); z.srcPort = gets (x, "src"); z.dstPort = gets (x, "dst");
                z.srcChannel = juce::jlimit (0, 16, geti (x, "srcChannel", 0));
                z.dstChannel = juce::jlimit (0, 16, geti (x, "dstChannel", 0));
                z.lowNote = juce::jlimit (0, 127, geti (x, "low", 0));
                z.highNote = juce::jlimit (z.lowNote, 127, geti (x, "high", 127));
                z.transpose = juce::jlimit (-48, 48, geti (x, "transpose", 0));
                z.velMin = juce::jlimit (1, 127, geti (x, "velMin", 1));
                z.velMax = juce::jlimit (z.velMin, 127, geti (x, "velMax", 127));
                z.velCurve = juce::jlimit (-100, 100, geti (x, "velCurve", 0));
                z.fixedVelocity = juce::jlimit (0, 127, geti (x, "fixedVelocity", 0));
                z.passMask = (uint32_t) geti (x, "pass", (int) Pass::performance);
                z.ccMaps = unarr<CcMap> (get (x, "ccMaps"), [] (const juce::var& c)
                {
                    return CcMap { (uint8_t) juce::jlimit (0, 127, geti (c, "from", 0)), (uint8_t) juce::jlimit (0, 127, geti (c, "to", 0)) };
                });
                if (z.ccMaps.size() > 8) z.ccMaps.resize (8);
                z.chord = juce::jlimit (0, chordTypeCount() - 1, geti (x, "chord", 0));
                z.arp.mode = juce::jlimit (0, ArpMode::count - 1, geti (x, "arpMode", 0));
                z.arp.rateTicks = arpRate (arpRateIndexForTicks (geti (x, "arpRate", 6))).ticks;
                z.arp.octaves = juce::jlimit (1, 4, geti (x, "arpOctaves", 1));
                z.arp.gatePercent = juce::jlimit (5, 100, geti (x, "arpGate", 50));
                z.arp.latch = getb (x, "arpLatch", false);
                return z;
            });
            return song;
        });
        if (s.songs.empty()) s.songs.push_back ({});
        s.currentSong = juce::jlimit (0, (int) s.songs.size() - 1, geti (v, "currentSong", 0));

        s.controls = unarr<LiveControl> (get (v, "controls"), [] (const juce::var& o)
        {
            LiveControl c;
            c.srcPort = gets (o, "src"); c.isNote = getb (o, "isNote", true);
            c.channel = juce::jlimit (0, 16, geti (o, "channel", 0));
            c.number = juce::jlimit (0, 127, geti (o, "number", 0));
            c.action = (Action) juce::jlimit (0, (int) Action::muteDevice, geti (o, "action", 0));
            c.param = gets (o, "param"); c.block = getb (o, "block", true);
            return c;
        });
        return s;
    }

    bool Session::save (const juce::File& f) const
    {
        f.getParentDirectory().createDirectory();
        juce::TemporaryFile tmp (f);
        if (! tmp.getFile().replaceWithText (juce::JSON::toString (toVar(), false)))
            return false;
        return tmp.overwriteTargetFileWithTemporary();   // never leaves a half-written file
    }

    bool Session::load (const juce::File& f, Session& out, juce::String& error)
    {
        if (! f.existsAsFile()) { error = TR ("File not found"); return false; }
        juce::var v;
        auto result = juce::JSON::parse (f.loadFileAsString(), v);
        if (result.failed()) { error = result.getErrorMessage(); return false; }
        const auto format = gets (v, "format");
        if (format != "swtd.br41nrod.session" && format != "swtd.mididoctor.session") { error = TR ("Not a BR41NROD setlist"); return false; }
        out = fromVar (v);
        return true;
    }
}
