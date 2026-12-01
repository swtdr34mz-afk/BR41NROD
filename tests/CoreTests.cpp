// Tests for the JUCE-free core. Build: cmake --build build --target CoreTests && ./build/CoreTests
#include "../core/Analyzers.h"
#include "../core/Describe.h"
#include "../core/EventLog.h"
#include "../core/SpscFifo.h"
#include "../core/Routing.h"
#include "../core/Clock.h"
#include "../core/Arp.h"
#include "../core/MidiFile.h"
#include "../core/HttpLite.h"
#include "../core/Groove.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <random>

#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace swtd::br41nrod;

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { ++checks; auto _a = (a); auto _b = (b); if (! (_a == _b)) { ++failures; \
    std::printf ("FAIL %s:%d  %s == %s\n   got: [%s]\n  want: [%s]\n", __FILE__, __LINE__, #a, #b, std::string (_a).c_str(), std::string (_b).c_str()); } } while (0)

static MidiEvent ev (double t, std::vector<uint8_t> b, uint16_t port = 0)
{
    return MidiEvent::make (t, port, b.data(), (uint32_t) b.size());
}

static Description d (std::vector<uint8_t> b) { return describe (b.data(), (int) b.size()); }

static void testDescribe()
{
    CHECK_EQ (noteName (60), "C3");
    CHECK_EQ (noteName (60, 4), "C4");
    CHECK_EQ (noteName (0), "C-2");
    CHECK_EQ (noteName (69), "A3");

    auto on = d ({ 0x91, 60, 100 });
    CHECK (on.type == MsgType::noteOn);
    CHECK (on.channel == 2);
    CHECK_EQ (on.data, "C3  vel 100");
    CHECK_EQ (on.meaning, "Middle C");

    auto zeroVel = d ({ 0x90, 64, 0 });
    CHECK (zeroVel.type == MsgType::noteOff);
    CHECK (zeroVel.category == Category::notes);

    auto cc = d ({ 0xB1, 74, 64 });
    CHECK (cc.type == MsgType::controlChange);
    CHECK_EQ (cc.data, "74 = 64");
    CHECK_EQ (cc.meaning, "Brightness");

    auto sus = d ({ 0xB0, 64, 127 });
    CHECK_EQ (sus.meaning, "Sustain Pedal (on)");

    auto pc = d ({ 0xC0, 12 });
    CHECK_EQ (pc.data, "12");
    CHECK_EQ (pc.meaning, "Program 13 (counting from 1)");

    auto pbCentre = d ({ 0xE0, 0x00, 0x40 });
    CHECK_EQ (pbCentre.data, "0");
    CHECK_EQ (pbCentre.meaning, "Centre");

    auto pbUp = d ({ 0xE0, 0x00, 0x48 }); // +1024
    CHECK_EQ (pbUp.data, "+1024");
    CHECK_EQ (pbUp.meaning, "+0.25 semitones at ±2");

    auto pbMin = d ({ 0xE0, 0x00, 0x00 });
    CHECK_EQ (pbMin.data, "-8192");

    auto idReq = d ({ 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 });
    CHECK (idReq.type == MsgType::sysEx);
    CHECK_EQ (idReq.meaning, "Identity Request · 6 bytes");

    auto idRep = d ({ 0xF0, 0x7E, 0x00, 0x06, 0x02, 0x47, 0x01, 0x02, 0x03, 0x04, 0, 0, 0, 0, 0xF7 });
    CHECK_EQ (idRep.meaning, "Identity Reply · Akai · 15 bytes");

    auto elektron = d ({ 0xF0, 0x00, 0x20, 0x3C, 0x01, 0xF7 });
    CHECK_EQ (elektron.meaning, "Elektron · 6 bytes");

    CHECK (d ({ 0xF8 }).category == Category::clock);
    CHECK (d ({ 0xFA }).category == Category::transport);
    CHECK (d ({ 0xFE }).category == Category::activeSensing);

    auto spp = d ({ 0xF2, 0x10, 0x00 }); // 16 sixteenths = bar 2
    CHECK_EQ (spp.meaning, "Bar 2, 16th 1 (4/4)");

    uint8_t hex[] = { 0xB1, 0x4A, 0x40 };
    CHECK_EQ (toHex (hex, 3), "B1 4A 40");

    uint8_t okSx[] = { 0xF0, 0x41, 0x10, 0xF7 };
    CHECK_EQ (checkSysEx (okSx, 4, false), "");
    uint8_t noEnd[] = { 0xF0, 0x41, 0x10, 0x20 };
    CHECK_EQ (checkSysEx (noEnd, 4, false), "Missing F7 end byte");
    uint8_t badData[] = { 0xF0, 0x41, 0x90, 0xF7 };
    CHECK_EQ (checkSysEx (badData, 4, false), "Status byte inside data at position 2");

    // Never crash on odd input
    d ({});
    d ({ 0x90 });
    d ({ 0x05, 0x06 });
    d ({ 0xF4 });
}

static void testStuckNotes()
{
    StuckNoteTracker t;
    t.process (ev (0, { 0x91, 60, 100 }));
    t.process (ev (10, { 0x91, 64, 90 }));
    t.process (ev (20, { 0x81, 64, 0 }));
    CHECK (t.heldCount() == 1);

    auto stuck = t.heldLongerThan (5000, 3000);
    CHECK (stuck.size() == 1);
    CHECK (stuck.size() == 1 && stuck[0].note == 60 && stuck[0].channel == 2);

    t.process (ev (30, { 0x91, 60, 0 })); // velocity 0 releases
    CHECK (t.heldCount() == 0);

    t.process (ev (40, { 0x90, 50, 100 }));
    t.process (ev (41, { 0x90, 52, 100 }));
    t.process (ev (42, { 0x90, 52, 100 })); // retrigger counts once
    CHECK (t.heldCount() == 2);
    t.process (ev (50, { 0xB0, 123, 0 }));  // All Notes Off ch 1
    CHECK (t.heldCount() == 0);

    t.process (ev (60, { 0x90, 50, 100 }, 1));
    t.process (ev (61, { 0x90, 50, 100 }, 2));
    t.clearPort (1);
    CHECK (t.heldCount() == 1);
}

static void testClock()
{
    ClockAnalyzer c;
    const double bpm = 120.0, tick = 60000.0 / (bpm * 24.0); // 20.833 ms
    c.process (ev (0, { 0xFA }));
    CHECK (c.isRunning());
    double t = 0;
    for (int i = 0; i < 200; ++i)
    {
        const double wobble = (i % 2 == 0 ? 0.3 : -0.3);
        c.process (ev (t + wobble, { 0xF8 }));
        t += tick;
    }
    CHECK (std::abs (c.bpm() - 120.0) < 0.1);
    CHECK (c.jitterMs() > 0.4 && c.jitterMs() < 0.8);
    CHECK (c.dropouts() == 0);

    t += tick * 3; // two missing ticks
    c.process (ev (t, { 0xF8 }));
    CHECK (c.dropouts() == 1);

    c.process (ev (t + 1, { 0xFC }));
    CHECK (! c.isRunning());
    CHECK (c.isReceiving (t + 100));
    CHECK (! c.isReceiving (t + 2000));
}

static void testLog()
{
    EventLog log (4);
    for (int i = 0; i < 6; ++i) log.add (ev (i, { 0xF8 }));
    CHECK (log.size() == 4);
    CHECK (log.totalAdded() == 6);
    CHECK (log.at (0).timeMs == 2.0);
    CHECK (log.at (3).timeMs == 5.0);

    std::vector<uint8_t> big (1000, 0x10); big.front() = 0xF0; big.back() = 0xF7;
    auto e = MidiEvent::make (0, 0, big.data(), (uint32_t) big.size());
    CHECK (e.truncated);
    CHECK (e.storedSize() == MidiEvent::maxInlineBytes);
    CHECK (e.size == 1000);
}

static void testFifoThreads()
{
    SpscFifo<MidiEvent> fifo (1024);
    const int total = 200000;
    std::thread producer ([&] {
        for (int i = 0; i < total; )
        {
            uint8_t b[3] = { 0x90, (uint8_t) (i % 128), 100 };
            if (fifo.push (MidiEvent::make ((double) i, 0, b, 3))) ++i;
            else std::this_thread::yield();
        }
    });
    int received = 0; bool inOrder = true; double last = -1;
    MidiEvent e;
    while (received < total)
    {
        if (fifo.pop (e)) { inOrder = inOrder && e.timeMs > last; last = e.timeMs; ++received; }
        else std::this_thread::yield();
    }
    producer.join();
    CHECK (received == total);
    CHECK (inOrder);

    SpscFifo<int> small (2);
    CHECK (small.push (1)); CHECK (small.push (2)); CHECK (! small.push (3));
    CHECK (small.getDropped() == 1);
}


struct Sent { int dst; std::vector<uint8_t> bytes; };
static void collect (void* ctx, int dst, const uint8_t* b, int n)
{
    static_cast<std::vector<Sent>*> (ctx)->push_back ({ dst, std::vector<uint8_t> (b, b + n) });
}

static void testRouting()
{
    Router router;
    std::vector<Sent> out;
    Router::Sink sink { collect, &out };
    auto send = [&] (int port, std::vector<uint8_t> b) { router.process (port, b.data(), (int) b.size(), sink); };

    // Nothing routed before a table is set
    send (0, { 0x90, 60, 100 });
    CHECK (out.empty());

    // Split: below C3 -> bass synth (port 1, ch 1, -12), C3 and up -> lead (port 2, ch 2),
    // layer C4+ hard hits -> sampler (port 3, ch 3, +12)
    RouteTable t;
    Route bass; bass.srcPort = 0; bass.dstPort = 1; bass.dstChannel = 1; bass.lowNote = 36; bass.highNote = 59; bass.transpose = -12; bass.fixedVelocity = 100;
    Route lead; lead.srcPort = 0; lead.dstPort = 2; lead.dstChannel = 2; lead.lowNote = 60; lead.highNote = 84; lead.velCurve = 30;
    Route stab; stab.srcPort = 0; stab.dstPort = 3; stab.dstChannel = 3; stab.lowNote = 72; stab.highNote = 84; stab.transpose = 12; stab.velMin = 91;
    lead.ccMaps[0] = { 1, 74 }; lead.numCcMaps = 1;
    t.routes = { bass, lead, stab };
    router.setTable (t);

    out.clear(); send (0, { 0x90, 48, 30 });               // C2 -> bass
    CHECK (out.size() == 1 && out[0].dst == 1 && out[0].bytes == (std::vector<uint8_t> { 0x90, 36, 100 }));

    out.clear(); send (0, { 0x90, 64, 64 });               // E3 soft -> lead only, louder by curve
    CHECK (out.size() == 1 && out[0].dst == 2 && out[0].bytes[0] == 0x91 && out[0].bytes[1] == 64 && out[0].bytes[2] > 64);

    out.clear(); send (0, { 0x90, 76, 120 });              // E4 hard -> lead + stab layer
    CHECK (out.size() == 2);
    CHECK (out.size() == 2 && out[1].dst == 3 && out[1].bytes == (std::vector<uint8_t> { 0x92, 88, 120 }));

    out.clear(); send (0, { 0x90, 77, 50 });               // F4 soft -> no stab
    CHECK (out.size() == 1 && out[0].dst == 2);

    // Zones change while E4 is held: Note Off must still reach both original targets
    RouteTable empty; router.setTable (empty);
    out.clear(); send (0, { 0x80, 76, 0 });
    CHECK (out.size() == 2);
    CHECK (out.size() == 2 && out[0].bytes == (std::vector<uint8_t> { 0x81, 76, 0 }) && out[1].bytes == (std::vector<uint8_t> { 0x82, 88, 0 }));
    out.clear(); send (0, { 0x80, 76, 0 });                // second Note Off: nothing left to release
    CHECK (out.empty());
    router.setTable (t);

    out.clear(); send (0, { 0xB0, 1, 99 });                // mod wheel: lead remaps to CC 74, others keep CC 1
    CHECK (out.size() == 3);
    bool sawRemap = false;
    for (auto& s : out) if (s.dst == 2 && s.bytes == std::vector<uint8_t> { 0xB1, 74, 99 }) sawRemap = true;
    CHECK (sawRemap);

    out.clear(); send (5, { 0x90, 60, 100 });              // other source port: not routed
    CHECK (out.empty());

    out.clear(); send (0, { 0xF8 });                       // clock not in default pass mask
    CHECK (out.empty());

    // Muted output
    RouteTable muted = t; muted.mutedOutputs[2] = true; router.setTable (muted);
    out.clear(); send (0, { 0x90, 62, 100 });
    CHECK (out.empty());
    router.setTable (t);

    // Trigger: pad note on port 0, ch 10, note 51 drives the app and is not passed on
    RouteTable trig = t; Route drums; drums.srcPort = 0; drums.dstPort = 4; trig.routes.push_back (drums);
    trig.blocked.push_back ({ 0, true, 10, 51 }); router.setTable (trig);
    out.clear(); send (0, { 0x99, 51, 127 }); send (0, { 0x89, 51, 0 });
    CHECK (out.empty());
    out.clear(); send (0, { 0x99, 30, 127 });              // below every zone: only the drum route
    CHECK (out.size() == 1 && out[0].dst == 4);
    out.clear(); send (0, { 0x89, 30, 0 });
    CHECK (out.size() == 1 && out[0].bytes == (std::vector<uint8_t> { 0x89, 30, 0 }));

    // Retrigger of the same note sends a Note Off before the new Note On
    router.setTable (t);
    out.clear(); send (0, { 0x90, 65, 100 }); send (0, { 0x90, 65, 100 });
    CHECK (out.size() == 3 && out[1].bytes[0] == 0x81);
    out.clear(); send (0, { 0x80, 65, 0 });
    CHECK (out.size() == 1);

    // All Notes Off from the source releases everything held on that channel
    router.releaseAllFrom (0, sink);                       // start clean (earlier tests left notes down)
    CHECK (router.heldTargetCount() == 0);
    out.clear(); send (0, { 0x90, 40, 100 }); send (0, { 0x90, 70, 100 });
    out.clear(); send (0, { 0xB0, 123, 0 });
    int offs = 0; for (auto& s : out) if ((s.bytes[0] & 0xF0) == 0x80) ++offs;
    CHECK (offs == 2);
    CHECK (router.heldTargetCount() == 0);

    // releaseAllFrom
    send (0, { 0x90, 60, 100 });
    out.clear(); router.releaseAllFrom (0, sink);
    CHECK (out.size() == 1 && (out[0].bytes[0] & 0xF0) == 0x80);

    // Velocity helpers
    Route v; CHECK (applyVelocity (v, 64) == 64);
    v.velCurve = 100; CHECK (applyVelocity (v, 32) > 64);
    v.velCurve = -100; CHECK (applyVelocity (v, 100) < 70);
    CHECK (applyVelocity (v, 1) >= 1);
}

static void testRoutingThreads()
{
    // One thread plays notes while the message thread swaps tables: no crash, no hanging note.
    Router router;
    std::atomic<int> ons { 0 }, offs { 0 };
    struct Ctx { std::atomic<int>* on; std::atomic<int>* off; } ctx { &ons, &offs };
    Router::Sink sink { [] (void* c, int, const uint8_t* b, int) {
        auto* x = static_cast<Ctx*> (c);
        if ((b[0] & 0xF0) == 0x90) x->on->fetch_add (1); else if ((b[0] & 0xF0) == 0x80) x->off->fetch_add (1);
    }, &ctx };
    RouteTable a; Route r; r.srcPort = 0; r.dstPort = 1; a.routes = { r };
    RouteTable b; Route r2 = r; r2.transpose = 7; Route r3 = r; r3.dstPort = 2; b.routes = { r2, r3 };
    std::atomic<bool> done { false };
    std::thread player ([&] {
        for (int i = 0; i < 20000; ++i)
        {
            uint8_t on[3] = { 0x90, (uint8_t) (40 + i % 40), 100 }, off[3] = { 0x80, (uint8_t) (40 + i % 40), 0 };
            router.process (0, on, 3, sink);
            router.process (0, off, 3, sink);
        }
        done = true;
    });
    int swaps = 0;
    while (! done) { router.setTable ((swaps++ % 2) ? a : b); }
    player.join();
    CHECK (ons.load() == offs.load());
    CHECK (swaps > 10);
}

static void testMasterClock()
{
    ClockTimeline c;
    c.start (1000.0, 120.0);
    CHECK (std::abs (c.periodMs() - 20.8333) < 0.001);
    CHECK (c.tickAt (1000.0) == 0);
    CHECK (c.tickAt (1020.0) == 0);
    CHECK (c.tickAt (1021.0) == 1);
    CHECK (std::abs (c.tickTime (24) - 1500.0) < 0.001);      // one beat = 500 ms

    c.setBpm (60.0, 1500.0);                                   // tempo change at tick 24
    CHECK (c.tickAt (1500.0) == 24);
    CHECK (std::abs (c.tickTime (25) - (1500.0 + 20.8333)) < 0.01); // next tick keeps old spacing
    CHECK (std::abs (c.tickTime (26) - c.tickTime (25) - 41.6667) < 0.01);

    c.nudge (5.0);
    CHECK (std::abs (c.tickTime (26) - c.tickTime (25) - 41.6667) < 0.01);

    TapTempo tap;
    CHECK (tap.tap (0) == 0.0);
    CHECK (std::abs (tap.tap (500) - 120.0) < 0.01);
    tap.tap (1000); CHECK (std::abs (tap.tap (1500) - 120.0) < 0.01);
    CHECK (tap.tap (5000) == 0.0);                             // long pause starts over

    auto bb = barBeatFromTicks (0); CHECK (bb.bar == 1 && bb.beat == 1);
    bb = barBeatFromTicks (24 * 5); CHECK (bb.bar == 2 && bb.beat == 2);
}


// ---- Chords and arpeggiator ---------------------------------------------------------------

static void testChords()
{
    Router router;
    std::vector<Sent> out;
    Router::Sink sink { collect, &out };
    auto send = [&] (std::vector<uint8_t> b) { router.process (0, b.data(), (int) b.size(), sink); };

    RouteTable t;
    Route r; r.srcPort = 0; r.dstPort = 1; r.dstChannel = 3; r.chord = 7; // Min7
    t.routes = { r };
    router.setTable (t);
    CHECK (std::string (chordShape (7).name) == "Min7");

    send ({ 0x90, 57, 90 });   // A2 -> A C E G
    CHECK (out.size() == 4);
    std::vector<int> notes;
    for (auto& o : out) { CHECK (o.dst == 1 && o.bytes[0] == 0x92 && o.bytes[2] == 90); notes.push_back (o.bytes[1]); }
    CHECK ((notes == std::vector<int> { 57, 60, 64, 67 }));

    // The zone changes to a major chord while A2 is down: Note Off still ends the minor 7 notes
    r.chord = 1; t.routes = { r }; router.setTable (t);
    out.clear(); send ({ 0x80, 57, 0 });
    CHECK (out.size() == 4);
    for (auto& o : out) CHECK (o.bytes[0] == 0x82);
    CHECK (router.heldTargetCount() == 0);

    // Chord notes above 127 are dropped, not wrapped
    out.clear(); send ({ 0x90, 125, 90 });
    CHECK (out.size() == 1 && out[0].bytes[1] == 125);   // major: 125, (129), (132)
    send ({ 0x80, 125, 0 });
    CHECK (router.heldTargetCount() == 0);
}

struct ArpOut { double tick; int dst; std::vector<uint8_t> b; };
struct ArpCollect { std::vector<ArpOut> v; double now = 0; };
static void arpCollect (void* c, int dst, const uint8_t* b, int n)
{
    auto* a = static_cast<ArpCollect*> (c);
    a->v.push_back ({ a->now, dst, std::vector<uint8_t> (b, b + n) });
}

static std::vector<int> arpOnNotes (const ArpCollect& c)
{
    std::vector<int> r;
    for (auto& o : c.v) if ((o.b[0] & 0xF0) == 0x90 && o.b[2] > 0) r.push_back (o.b[1]);
    return r;
}

static void runTicks (ArpBank& bank, ArpCollect& c, MidiSink& sink, double from, double to, double stepTicks = 0.05)
{
    for (double t = from; t < to - 1e-9; t += stepTicks) { c.now = t; bank.process (t, sink); }
}

static void testArpPatterns()
{
    const std::vector<int> chord { 64, 60, 67 };   // played E, C, G
    auto pattern = [&] (int mode, int octaves, int steps) {
        ArpBank bank; ArpCollect c; MidiSink sink { arpCollect, &c };
        ArpSettings s; s.mode = mode; s.rateTicks = 6; s.octaves = octaves; s.gatePercent = 50;
        bank.configure (0, s, 2, 0, sink);
        for (int n : chord) bank.keyDown (0, (uint8_t) n, 100, 0, sink);
        runTicks (bank, c, sink, 0.0, 6.0 * steps - 0.01);
        return arpOnNotes (c);
    };
    CHECK ((pattern (ArpMode::up, 1, 6)       == std::vector<int> { 60, 64, 67, 60, 64, 67 }));
    CHECK ((pattern (ArpMode::down, 1, 4)     == std::vector<int> { 67, 64, 60, 67 }));
    CHECK ((pattern (ArpMode::upDown, 1, 6)   == std::vector<int> { 60, 64, 67, 64, 60, 64 }));
    CHECK ((pattern (ArpMode::asPlayed, 1, 4) == std::vector<int> { 64, 60, 67, 64 }));
    CHECK ((pattern (ArpMode::up, 2, 7)       == std::vector<int> { 60, 64, 67, 72, 76, 79, 60 }));
    auto rnd = pattern (ArpMode::random, 2, 40);
    CHECK (rnd.size() == 40);
    bool allIn = true; for (int n : rnd) allIn = allIn && (n == 60 || n == 64 || n == 67 || n == 72 || n == 76 || n == 79);
    CHECK (allIn);
}

static void testArpTiming()
{
    ArpBank bank; ArpCollect c; MidiSink sink { arpCollect, &c };
    ArpSettings s; s.mode = ArpMode::up; s.rateTicks = 6; s.gatePercent = 50;
    bank.configure (3, s, 5, 1, sink);

    // Key pressed in the middle of a step: first note at once, then on the 1/16 grid
    runTicks (bank, c, sink, 0.0, 2.0);
    bank.keyDown (3, 60, 80, 0, sink);
    bank.keyDown (3, 67, 81, 0, sink);
    runTicks (bank, c, sink, 2.0, 24.0);

    std::vector<double> onTimes, offTimes;
    for (auto& o : c.v)
    {
        CHECK (o.dst == 5 && (o.b[0] & 0x0F) == 1);
        if ((o.b[0] & 0xF0) == 0x90) onTimes.push_back (o.tick); else offTimes.push_back (o.tick);
    }
    CHECK (onTimes.size() == 4);
    if (onTimes.size() == 4)
    {
        CHECK (std::abs (onTimes[0] - 2.0) < 0.06);          // at once, not waiting for tick 6
        CHECK (std::abs (onTimes[1] - 6.0) < 0.06);          // then on the grid
        CHECK (std::abs (onTimes[2] - 12.0) < 0.06);
        CHECK (std::abs (onTimes[3] - 18.0) < 0.06);
    }
    CHECK (offTimes.size() >= 3);
    if (offTimes.size() >= 3)
    {
        CHECK (std::abs (offTimes[1] - 9.0) < 0.06);         // 50 % gate of a 6-tick step
        CHECK (std::abs (offTimes[2] - 15.0) < 0.06);
    }

    // Releasing the keys stops the sounding note at once
    c.v.clear();
    bank.keyUp (3, 60, sink); bank.keyUp (3, 67, sink);
    runTicks (bank, c, sink, 24.0, 40.0);
    CHECK (arpOnNotes (c).empty());
    CHECK (! bank.isSounding (3));

    // Transport restart (clock jumps back to 0): arp keeps going on the new grid
    c.v.clear();
    bank.keyDown (3, 62, 90, 0, sink);
    runTicks (bank, c, sink, 40.0, 44.0);
    runTicks (bank, c, sink, -0.5, 7.0);
    auto ons = arpOnNotes (c);
    CHECK (ons.size() >= 3);
    bank.releaseAll (sink);
    CHECK (! bank.isSounding (3) && bank.heldCount (3) == 0);
}

static void testArpLatch()
{
    ArpBank bank; ArpCollect c; MidiSink sink { arpCollect, &c };
    ArpSettings s; s.mode = ArpMode::up; s.rateTicks = 12; s.latch = true;
    bank.configure (0, s, 1, 0, sink);

    bank.keyDown (0, 60, 100, 0, sink); bank.keyDown (0, 63, 100, 0, sink);
    bank.keyUp (0, 60, sink); bank.keyUp (0, 63, sink);
    runTicks (bank, c, sink, 0.0, 48.0);
    CHECK ((arpOnNotes (c) == std::vector<int> { 60, 63, 60, 63 }));   // keeps playing with hands off

    // A new chord replaces the latched one
    c.v.clear();
    bank.keyDown (0, 65, 100, 0, sink); bank.keyUp (0, 65, sink);
    runTicks (bank, c, sink, 48.0, 72.0);
    CHECK ((arpOnNotes (c) == std::vector<int> { 65, 65 }));

    // Latch off: nothing is physically down, so it stops
    c.v.clear();
    s.latch = false; bank.configure (0, s, 1, 0, sink);
    runTicks (bank, c, sink, 72.0, 96.0);
    CHECK (arpOnNotes (c).empty());
    CHECK (! bank.isSounding (0));
}

static void testArpThroughRouter()
{
    Router router; ArpBank bank;
    router.setArpBank (&bank);
    ArpCollect c; MidiSink sink { arpCollect, &c };
    auto send = [&] (std::vector<uint8_t> b) { router.process (0, b.data(), (int) b.size(), sink); };

    RouteTable t;
    Route r; r.srcPort = 0; r.dstPort = 4; r.dstChannel = 2; r.chord = 2; r.arpSlot = 0;   // minor chord -> arp
    t.routes = { r };
    router.setTable (t);
    ArpSettings s; s.mode = ArpMode::up; s.rateTicks = 6;
    bank.configure (0, s, 4, 1, sink);

    send ({ 0x90, 57, 100 });             // one finger: A minor arpeggio
    CHECK (c.v.empty());                  // nothing sent directly
    CHECK (bank.heldCount (0) == 3);
    runTicks (bank, c, sink, 0.0, 18.0);
    CHECK ((arpOnNotes (c) == std::vector<int> { 57, 60, 64 }));
    for (auto& o : c.v) CHECK (o.dst == 4 && (o.b[0] & 0x0F) == 1);

    // Zone switched to a plain route while the key is down: Note Off still reaches the arp
    Route plain = r; plain.arpSlot = -1; plain.chord = 0; t.routes = { plain }; router.setTable (t);
    send ({ 0x80, 57, 0 });
    CHECK (bank.heldCount (0) == 0);
    CHECK (router.heldTargetCount() == 0);
    c.v.clear(); runTicks (bank, c, sink, 18.0, 30.0);
    CHECK (arpOnNotes (c).empty());
}

static void testArpThreads()
{
    // Keys hammered from a MIDI thread while the clock thread runs the arp: every Note On gets its Note Off.
    Router router; ArpBank bank; router.setArpBank (&bank);
    struct Counter { std::array<std::atomic<int>, 128> on {}; std::atomic<int> total { 0 }; } cnt;
    MidiSink sink { [] (void* ctx, int, const uint8_t* b, int) {
        auto& k = *static_cast<Counter*> (ctx);
        if ((b[0] & 0xF0) == 0x90 && b[2] > 0) { k.on[b[1]]++; k.total++; }
        else if ((b[0] & 0xF0) == 0x80) k.on[b[1]]--;
    }, &cnt };

    RouteTable t;
    Route r; r.srcPort = 0; r.dstPort = 1; r.chord = 5; r.arpSlot = 2;
    t.routes = { r }; router.setTable (t);
    ArpSettings s; s.mode = ArpMode::random; s.rateTicks = 3; s.gatePercent = 90;
    bank.configure (2, s, 1, 0, sink);

    std::atomic<bool> run { true };
    std::thread clock ([&] { double tick = 0; while (run) { bank.process (tick, sink); tick += 0.37; } });
    std::thread midi ([&] {
        std::mt19937 g (7);
        for (int i = 0; i < 20000; ++i)
        {
            const uint8_t n = (uint8_t) (40 + g() % 30);
            const uint8_t on[3] = { 0x90, n, 100 }, off[3] = { 0x80, n, 0 };
            router.process (0, on, 3, sink);
            if (g() % 3) router.process (0, off, 3, sink);
        }
        for (int n = 0; n < 128; ++n) { const uint8_t off[3] = { 0x80, (uint8_t) n, 0 }; router.process (0, off, 3, sink); }
    });
    midi.join();
    std::this_thread::sleep_for (std::chrono::milliseconds (20));
    run = false; clock.join();
    bank.process (1e9, sink);

    int hanging = 0; for (auto& x : cnt.on) hanging += x.load();
    CHECK (cnt.total.load() > 100);
    CHECK (hanging == 0);
    CHECK (bank.heldCount (2) == 0);
}

// ---- MIDI file -------------------------------------------------------------------------------

static uint32_t readVar (const std::vector<uint8_t>& f, size_t& i)
{
    uint32_t v = 0;
    while (true) { const uint8_t b = f[i++]; v = (v << 7) | (b & 0x7F); if (! (b & 0x80)) return v; }
}

struct ParsedEvent { uint32_t tick; std::vector<uint8_t> b; };
static std::vector<std::vector<ParsedEvent>> parseSmf (const std::vector<uint8_t>& f, int& ppq)
{
    std::vector<std::vector<ParsedEvent>> tracks;
    if (f.size() < 14 || std::string (f.begin(), f.begin() + 4) != "MThd") return tracks;
    const int n = (f[10] << 8) | f[11];
    ppq = (f[12] << 8) | f[13];
    size_t i = 14;
    for (int t = 0; t < n && i + 8 <= f.size(); ++t)
    {
        if (std::string (f.begin() + (long) i, f.begin() + (long) i + 4) != "MTrk") break;
        const uint32_t len = (uint32_t) (f[i + 4] << 24 | f[i + 5] << 16 | f[i + 6] << 8 | f[i + 7]);
        size_t p = i + 8; const size_t end = p + len;
        std::vector<ParsedEvent> evs; uint32_t tick = 0;
        while (p < end)
        {
            tick += readVar (f, p);
            ParsedEvent e { tick, {} };
            const uint8_t st = f[p];
            if (st == 0xFF) { const uint8_t type = f[p + 1]; p += 2; const uint32_t l = readVar (f, p);
                              e.b = { 0xFF, type }; e.b.insert (e.b.end(), f.begin() + (long) p, f.begin() + (long) (p + l)); p += l; }
            else { const int need = ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0) ? 2 : 3;
                   e.b.assign (f.begin() + (long) p, f.begin() + (long) p + need); p += (size_t) need; }
            evs.push_back (e);
        }
        tracks.push_back (evs);
        i = end;
    }
    return tracks;
}

static void testMidiFile()
{
    // 120 bpm: 500 ms = one beat = 480 ticks. Tempo goes to 60 bpm at 1000 ms.
    std::vector<TempoPoint> tempo { { 1000.0, 120.0 }, { 2000.0, 60.0 } };
    CHECK (std::abs (msToTicks (1500.0, 1000.0, tempo, 480) - 480.0) < 1e-6);
    CHECK (std::abs (msToTicks (2000.0, 1000.0, tempo, 480) - 960.0) < 1e-6);
    CHECK (std::abs (msToTicks (3000.0, 1000.0, tempo, 480) - 1440.0) < 1e-6);   // 1 s at 60 bpm = 1 beat

    RecordedTrack keys { "KeyStep 37", {} };
    auto add = [&] (double t, uint8_t a, uint8_t b, uint8_t c) { RecordedEvent e; e.timeMs = t; e.size = 3; e.bytes[0] = a; e.bytes[1] = b; e.bytes[2] = c; keys.events.push_back (e); };
    add (1000.0, 0x90, 60, 100);
    add (1500.0, 0x80, 60, 0);
    add (1500.0, 0xB0, 1, 64);
    add (3000.0, 0x91, 62, 90);   // never released: closed at the end
    RecordedEvent pc; pc.timeMs = 1200; pc.size = 2; pc.bytes[0] = 0xC0; pc.bytes[1] = 5; keys.events.push_back (pc);
    std::stable_sort (keys.events.begin(), keys.events.end(), [] (auto& a, auto& b) { return a.timeMs < b.timeMs; });

    auto file = writeMidiFile ("03 Neon Rain", { keys }, tempo, 1000.0, 3500.0);
    int ppq = 0;
    auto tracks = parseSmf (file, ppq);
    CHECK (ppq == 480);
    CHECK (tracks.size() == 2);
    if (tracks.size() != 2) return;

    // Conductor: title, 4/4, two tempos (500000 us, then 1000000 us at tick 960), end
    auto& c = tracks[0];
    CHECK (c.size() == 5);
    CHECK (c[0].b[1] == 0x03 && std::string (c[0].b.begin() + 2, c[0].b.end()) == "03 Neon Rain");
    CHECK (c[2].b[1] == 0x51 && c[2].tick == 0 && c[2].b[2] == 0x07 && c[2].b[3] == 0xA1 && c[2].b[4] == 0x20);
    CHECK (c[3].b[1] == 0x51 && c[3].tick == 960 && c[3].b[2] == 0x0F && c[3].b[3] == 0x42 && c[3].b[4] == 0x40);
    CHECK (c.back().b[1] == 0x2F);

    auto& k = tracks[1];
    CHECK (k.size() == 8);   // name, on, pc, off, cc, on, closing off, end
    if (k.size() != 8) return;
    CHECK (std::string (k[0].b.begin() + 2, k[0].b.end()) == "KeyStep 37");
    CHECK (k[1].tick == 0   && k[1].b == (std::vector<uint8_t> { 0x90, 60, 100 }));
    CHECK (k[2].tick == 192 && k[2].b == (std::vector<uint8_t> { 0xC0, 5 }));
    CHECK (k[3].tick == 480 && k[3].b[0] == 0x80);
    CHECK (k[4].tick == 480 && k[4].b[0] == 0xB0);
    CHECK (k[5].tick == 1440 && k[5].b == (std::vector<uint8_t> { 0x91, 62, 90 }));
    CHECK (k[6].tick == 1680 && k[6].b == (std::vector<uint8_t> { 0x81, 62, 0 }));   // 500 ms at 60 bpm = 240 ticks
    CHECK (k[7].b[1] == 0x2F);
}

static void testHttp()
{
    const uint8_t korg[] = { 0xF0, 0x7E, 0x00, 0x06, 0x02, 0x42, 0x51, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xF7 };
    const uint8_t elek[] = { 0xF0, 0x7E, 0x00, 0x06, 0x02, 0x00, 0x20, 0x3C, 0x0C, 0x00, 0x01, 0x00, 0x00, 0x00, 0xF7 };
    const uint8_t req[]  = { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };
    CHECK (identityReplyMaker (korg, (int) sizeof korg) == "Korg");
    CHECK (identityReplyMaker (elek, (int) sizeof elek) == "Elektron");
    CHECK (identityReplyMaker (req, (int) sizeof req).empty());

    auto r = parseHttpRequest ("GET /api/cmd?a=next&k=4711&name=Neon%20Rain+2 HTTP/1.1\r\nHost: x\r\n");
    CHECK (r.ok && r.method == "GET" && r.path == "/api/cmd");
    CHECK (r.query["a"] == "next" && r.query["k"] == "4711" && r.query["name"] == "Neon Rain 2");
    CHECK (parseHttpRequest ("GET / HTTP/1.0\r\n").path == "/");
    CHECK (! parseHttpRequest ("GARBAGE").ok);
    CHECK (! parseHttpRequest ("GET /../etc HTTP/1.1\r\n").ok);
    CHECK (! parseHttpRequest ("GET nopath HTTP/1.1\r\n").ok);
    CHECK (parseHttpRequest ("POST /api/cmd?a=bpm&v=121.5 HTTP/1.1").query["v"] == "121.5");
    CHECK (jsonEscape ("Say \"hi\"\n\\") == "Say \\\"hi\\\"\\n\\\\");
    CHECK (jsonEscape (std::string ("\x01", 1)) == "\\u0001");
    CHECK (sameSecret ("4711", "4711") && ! sameSecret ("4711", "4712") && ! sameSecret ("471", "4711"));
}

static void testGroove()
{
    // Straight: nothing moves
    Groove st;
    CHECK (st.isStraight() && st.warp (5.3) == 5.3 && st.unwarp (7.1) == 7.1);

    // 16th shuffle at 66.7 %: the off-beat 16ths move a third of a 16th later
    auto g = Groove::shuffle (16, 200.0 / 3.0);
    CHECK (std::abs (g.warp (1.0) - (1.0 + 1.0 / 3.0)) < 1e-6);
    CHECK (std::abs (g.warp (2.0) - 2.0) < 1e-9);
    CHECK (std::abs (g.warp (17.0) - (17.0 + 1.0 / 3.0)) < 1e-6);   // every bar
    // 8th shuffle at 75 %: the off-beat 8th lands three quarters into the beat
    auto g8 = Groove::shuffle (8, 75.0);
    CHECK (std::abs (g8.warp (2.0) - 3.0) < 1e-6);
    CHECK (std::abs (g8.warp (4.0) - 4.0) < 1e-9);

    // warp/unwarp round trip and always moving forward, also for a wild groove
    Groove w; for (int i = 0; i < 16; ++i) w.offsets[(size_t) i] = (float) ((i * 37 % 11) / 10.0 - 0.5);
    bool forward = true, round = true;
    double last = -1e9;
    for (double x = -20.0; x < 50.0; x += 0.013)
    {
        const double y = w.warp (x);
        forward = forward && y > last;
        last = y;
        round = round && std::abs (w.unwarp (y) - x) < 1e-6;
    }
    CHECK (forward);
    CHECK (round);
    w.amount = 0.0f;
    CHECK (w.isStraight());

    // A played MIDI groove: hats on every 16th, off-beats 20 ticks late (96 ppq), downbeats exact
    RecordedTrack tr { "Drums", {} };
    for (int bar = 0; bar < 2; ++bar)
        for (int s16 = 0; s16 < 16; ++s16)
        {
            const double tick = (bar * 16 + s16) * 24 + (s16 % 2 ? 7.2 : 0.0);   // 7.2 ticks = 0.3 sixteenth
            RecordedEvent e; e.timeMs = tick * 500.0 / 96.0; e.size = 3; e.bytes[0] = 0x99; e.bytes[1] = 42; e.bytes[2] = 100;
            tr.events.push_back (e);
            RecordedEvent off = e; off.timeMs += 20; off.bytes[0] = 0x89; off.bytes[2] = 0; tr.events.push_back (off);
        }
    std::stable_sort (tr.events.begin(), tr.events.end(), [] (auto& a, auto& b) { return a.timeMs < b.timeMs; });
    const auto file = writeMidiFile ("groove", { tr }, { { 0.0, 120.0 } }, 0.0, 4000.0, 96);
    const auto r = grooveFromMidiFile (file);
    CHECK (r.ok && r.hits == 32 && r.bars == 2 && std::abs (r.bpm - 120.0) < 0.01);
    CHECK (std::abs (r.groove.offsets[1] - 0.3f) < 0.02f && std::abs (r.groove.offsets[2]) < 0.02f && std::abs (r.groove.offsets[15] - 0.3f) < 0.02f);

    // Exactly quantized MIDI: no feel
    RecordedTrack q { "Q", {} };
    for (int i = 0; i < 16; ++i) { RecordedEvent e; e.timeMs = i * 125.0; e.size = 3; e.bytes[0] = 0x90; e.bytes[1] = 36; e.bytes[2] = 90; q.events.push_back (e); }
    CHECK (! grooveFromMidiFile (writeMidiFile ("q", { q }, { { 0.0, 120.0 } }, 0.0, 2000.0, 96)).ok);
    CHECK (! grooveFromMidiFile ({ 1, 2, 3 }).ok);

    // A breakbeat as audio: 2 bars at 100 BPM, clicks on 8ths, off-beat 8ths 30 ms late
    const double sr = 44100.0, bpm = 100.0;
    const double loop = 2 * 240.0 / bpm;
    std::vector<float> audio ((size_t) (loop * sr), 0.0f);
    std::vector<double> truth;
    for (int k = 0; k < 16; ++k)
    {
        const double t = k * 60.0 / bpm / 2.0 + (k % 2 ? 0.030 : 0.0);
        truth.push_back (t);
        const size_t s0 = (size_t) (t * sr);
        for (size_t j = 0; j < 2000 && s0 + j < audio.size(); ++j)
            audio[s0 + j] += (float) (0.8 * std::exp (-(double) j / 300.0) * ((j * 7919 % 13) / 6.0 - 1.0));
    }
    const auto hits = detectHits (audio.data(), (int) audio.size(), sr);
    CHECK (hits.size() == 16);
    bool near = hits.size() == 16;
    for (size_t k = 0; near && k < 16; ++k) near = std::abs (hits[k] - truth[k]) < 0.006;
    CHECK (near);
    const auto rb = grooveFromHits (hits, loop);
    CHECK (rb.ok && rb.bars == 2 && std::abs (rb.bpm - 100.0) < 0.01);
    const double expect = 0.030 / (60.0 / bpm / 4.0);   // 30 ms in sixteenths = 0.2
    CHECK (std::abs (rb.groove.offsets[2] - expect) < 0.04 && std::abs (rb.groove.offsets[4]) < 0.04);
}

int main()
{
    testDescribe();
    testStuckNotes();
    testClock();
    testLog();
    testFifoThreads();
    testRouting();
    testRoutingThreads();
    testMasterClock();
    testChords();
    testArpPatterns();
    testArpTiming();
    testArpLatch();
    testArpThroughRouter();
    testArpThreads();
    testMidiFile();
    testHttp();
    testGroove();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
