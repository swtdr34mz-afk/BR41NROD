#include "Routing.h"

#include <cmath>
#include <thread>

namespace swtd::br41nrod
{
    uint8_t applyVelocity (const Route& r, int v)
    {
        if (r.fixedVelocity > 0) return (uint8_t) (r.fixedVelocity > 127 ? 127 : r.fixedVelocity);
        if (r.velCurve == 0) return (uint8_t) v;
        const double gamma = std::pow (2.0, -(double) r.velCurve / 50.0);
        int out = (int) std::lround (127.0 * std::pow ((double) v / 127.0, gamma));
        return (uint8_t) (out < 1 ? 1 : (out > 127 ? 127 : out));
    }

    bool matchesTrigger (const Trigger& t, int srcPort, const uint8_t* b, int n)
    {
        if (n < 3) return false;
        if (t.srcPort >= 0 && t.srcPort != srcPort) return false;
        const int type = b[0] & 0xF0, ch = (b[0] & 0x0F) + 1;
        if (t.channel != 0 && t.channel != ch) return false;
        if (t.isNote) return (type == 0x90 || type == 0x80) && b[1] == t.number;
        return type == 0xB0 && b[1] == t.number;
    }

    Router::Router() : held ((size_t) maxPorts * 16 * 128) {}

    Router::~Router() { delete table.exchange (nullptr); }

    void Router::setTable (RouteTable t)
    {
        auto* fresh = new RouteTable (std::move (t));
        auto* old = table.exchange (fresh, std::memory_order_seq_cst);
        while (readers.load (std::memory_order_seq_cst) != 0)
            std::this_thread::yield();
        delete old;
    }

    int Router::heldTargetCount() const noexcept
    {
        int n = 0;
        for (const auto& h : held) n += h.count;
        return n;
    }

    void Router::noteOff (int srcPort, int ch0, int note, const Sink& sink) noexcept
    {
        auto& h = slot (srcPort, ch0, note);
        for (int i = 0; i < h.count; ++i)
        {
            const auto& t = h.targets[(size_t) i];
            const uint8_t msg[3] = { (uint8_t) (0x80 | (t.channel & 0x0F)), t.note, 0 };
            sink.send (sink.context, t.dst, msg, 3);
        }
        h.count = 0;
    }

    void Router::releaseAllFrom (int srcPort, const Sink& sink) noexcept
    {
        if (srcPort < 0 || srcPort >= maxPorts) return;
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (slot (srcPort, ch, n).count > 0)
                    noteOff (srcPort, ch, n, sink);
    }

    void Router::process (int srcPort, const uint8_t* b, int n, const Sink& sink) noexcept
    {
        if (n <= 0 || srcPort < 0 || srcPort >= maxPorts || sink.send == nullptr) return;

        const uint8_t st = b[0];
        const bool isChannel = st >= 0x80 && st < 0xF0;
        const int type = st & 0xF0;
        const int ch0 = st & 0x0F;

        // Note Off (or Note On with velocity 0): always goes exactly where its Note On went,
        // even if the zones changed meanwhile. This is what prevents hanging notes.
        if (isChannel && n >= 3 && (type == 0x80 || (type == 0x90 && b[2] == 0)))
        {
            readers.fetch_add (1, std::memory_order_seq_cst);
            const RouteTable* t = table.load (std::memory_order_seq_cst);
            bool blocked = false;
            if (t != nullptr)
                for (const auto& tr : t->blocked)
                    if (matchesTrigger (tr, srcPort, b, n)) { blocked = true; break; }
            readers.fetch_sub (1, std::memory_order_seq_cst);
            if (! blocked) noteOff (srcPort, ch0, b[1], sink);
            return;
        }

        readers.fetch_add (1, std::memory_order_seq_cst);
        const RouteTable* t = table.load (std::memory_order_seq_cst);
        if (t == nullptr) { readers.fetch_sub (1, std::memory_order_seq_cst); return; }

        for (const auto& tr : t->blocked)
            if (matchesTrigger (tr, srcPort, b, n)) { readers.fetch_sub (1, std::memory_order_seq_cst); return; }

        uint32_t category = 0;
        if (isChannel)
        {
            switch (type)
            {
                case 0x90: category = Pass::notes; break;
                case 0xA0: category = Pass::aftertouch; break;
                case 0xB0: category = Pass::controllers; break;
                case 0xC0: category = Pass::program; break;
                case 0xD0: category = Pass::aftertouch; break;
                case 0xE0: category = Pass::pitchBend; break;
                default: break;
            }
        }
        else if (st == 0xF0) category = Pass::sysEx;
        else if (st == 0xF8) category = Pass::clock;
        else if (st == 0xFA || st == 0xFB || st == 0xFC || st == 0xF2 || st == 0xF3) category = Pass::transport;

        if (category != 0)
        {
            for (const auto& r : t->routes)
            {
                if (r.dstPort < 0 || r.dstPort >= maxPorts || t->mutedOutputs[(size_t) r.dstPort]) continue;
                if (r.srcPort >= 0 && r.srcPort != srcPort) continue;
                if ((r.passMask & category) == 0) continue;
                if (isChannel && r.srcChannel != 0 && r.srcChannel != ch0 + 1) continue;

                const int outCh0 = r.dstChannel > 0 ? r.dstChannel - 1 : ch0;

                if (! isChannel)
                {
                    sink.send (sink.context, r.dstPort, b, n);
                    continue;
                }

                uint8_t out[3] = { (uint8_t) (type | outCh0), n > 1 ? b[1] : (uint8_t) 0, n > 2 ? b[2] : (uint8_t) 0 };

                if (type == 0x90 || type == 0xA0) // note-based: zone and transpose
                {
                    if (n < 3 || b[1] < r.lowNote || b[1] > r.highNote) continue;
                    const int note = b[1] + r.transpose;
                    if (note < 0 || note > 127) continue;
                    out[1] = (uint8_t) note;

                    if (type == 0x90)
                    {
                        if (b[2] < r.velMin || b[2] > r.velMax) continue; // layer window
                        out[2] = applyVelocity (r, b[2]);
                        auto& h = slot (srcPort, ch0, b[1]);
                        // Retrigger of a held note: release the previous copy on this target first.
                        for (int i = 0; i < h.count; ++i)
                            if (h.targets[(size_t) i].dst == r.dstPort && h.targets[(size_t) i].note == note
                                && h.targets[(size_t) i].channel == outCh0)
                            {
                                const uint8_t off[3] = { (uint8_t) (0x80 | outCh0), (uint8_t) note, 0 };
                                sink.send (sink.context, r.dstPort, off, 3);
                                h.targets[(size_t) i] = h.targets[(size_t) (h.count - 1)];
                                --h.count;
                                break;
                            }
                        if (h.count < (int) h.targets.size())
                            h.targets[(size_t) h.count++] = { (uint8_t) r.dstPort, (uint8_t) outCh0, (uint8_t) note };
                        else
                            continue; // more than 6 layers on one key: skip rather than risk a hanging note
                    }
                    sink.send (sink.context, r.dstPort, out, 3);
                }
                else if (type == 0xB0)
                {
                    for (int i = 0; i < r.numCcMaps && i < (int) r.ccMaps.size(); ++i)
                        if (r.ccMaps[(size_t) i].from == b[1]) { out[1] = r.ccMaps[(size_t) i].to; break; }
                    sink.send (sink.context, r.dstPort, out, 3);
                }
                else
                {
                    sink.send (sink.context, r.dstPort, out, (type == 0xC0 || type == 0xD0) ? 2 : 3);
                }
            }
        }
        readers.fetch_sub (1, std::memory_order_seq_cst);

        // All Notes Off / All Sound Off on the source: nothing is held any more on that channel.
        if (isChannel && type == 0xB0 && n >= 3 && (b[1] == 123 || b[1] == 120))
            for (int note = 0; note < 128; ++note)
                if (slot (srcPort, ch0, note).count > 0)
                    noteOff (srcPort, ch0, note, sink);
    }
}
