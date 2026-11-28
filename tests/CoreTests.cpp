// Tests for the JUCE-free core. Build: cmake --build build --target CoreTests && ./build/CoreTests
#include "../core/Analyzers.h"
#include "../core/Describe.h"
#include "../core/EventLog.h"
#include "../core/SpscFifo.h"
#include "../core/Routing.h"
#include "../core/Clock.h"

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
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
