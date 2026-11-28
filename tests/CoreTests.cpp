// Tests for the JUCE-free core. Build: cmake --build build --target CoreTests && ./build/CoreTests
#include "../core/Analyzers.h"
#include "../core/Describe.h"
#include "../core/EventLog.h"
#include "../core/SpscFifo.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace swtd::mididoc;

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

int main()
{
    testDescribe();
    testStuckNotes();
    testClock();
    testLog();
    testFifoThreads();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
