#include "Describe.h"

#include <cmath>
#include <cstdio>

namespace swtd::br41nrod
{
    namespace
    {
        const char* const ccNames[128] = {
            "Bank Select", "Modulation", "Breath", "", "Foot Controller", "Portamento Time", "Data Entry", "Volume",
            "Balance", "", "Pan", "Expression", "Effect 1", "Effect 2", "", "",
            "General Purpose 1", "General Purpose 2", "General Purpose 3", "General Purpose 4", "", "", "", "",
            "", "", "", "", "", "", "", "",
            "Bank Select LSB", "Modulation LSB", "Breath LSB", "", "Foot LSB", "Portamento Time LSB", "Data Entry LSB", "Volume LSB",
            "Balance LSB", "", "Pan LSB", "Expression LSB", "Effect 1 LSB", "Effect 2 LSB", "", "",
            "", "", "", "", "", "", "", "",
            "", "", "", "", "", "", "", "",
            "Sustain Pedal", "Portamento", "Sostenuto", "Soft Pedal", "Legato", "Hold 2", "Sound Variation", "Resonance",
            "Release Time", "Attack Time", "Brightness", "Decay Time", "Vibrato Rate", "Vibrato Depth", "Vibrato Delay", "Sound Controller 10",
            "General Purpose 5", "General Purpose 6", "General Purpose 7", "General Purpose 8", "Portamento Control", "", "", "",
            "High-Res Velocity Prefix", "", "", "Reverb Send", "Tremolo Depth", "Chorus Send", "Detune", "Phaser Depth",
            "Data Increment", "Data Decrement", "NRPN LSB", "NRPN MSB", "RPN LSB", "RPN MSB", "", "",
            "", "", "", "", "", "", "", "",
            "", "", "", "", "", "", "", "",
            "All Sound Off", "Reset All Controllers", "Local Control", "All Notes Off", "Omni Off", "Omni On", "Mono On", "Poly On"
        };

        std::string fmt (const char* f, int a)          { char b[64]; std::snprintf (b, sizeof b, f, a); return b; }
        std::string fmt (const char* f, int a, int c)   { char b[64]; std::snprintf (b, sizeof b, f, a, c); return b; }

        Description make (MsgType t, Category c, const char* name, int ch = 0)
        {
            Description d;
            d.type = t; d.category = c; d.typeName = name; d.channel = ch;
            return d;
        }
    }

    std::string noteName (int n, int middleCOctave)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        if (n < 0 || n > 127) return "?";
        const int octave = n / 12 + (middleCOctave - 5);
        return std::string (names[n % 12]) + std::to_string (octave);
    }

    const char* controllerName (int cc) { return (cc >= 0 && cc < 128) ? ccNames[cc] : ""; }

    std::string manufacturerName (const uint8_t* s, int n)
    {
        if (n < 2 || s[0] != 0xF0) return {};
        switch (s[1])
        {
            case 0x01: return "Sequential";
            case 0x04: return "Moog";
            case 0x0F: return "Ensoniq";
            case 0x10: return "Oberheim";
            case 0x18: return "E-mu";
            case 0x33: return "Clavia (Nord)";
            case 0x3E: return "Waldorf";
            case 0x40: return "Kawai";
            case 0x41: return "Roland";
            case 0x42: return "Korg";
            case 0x43: return "Yamaha";
            case 0x44: return "Casio";
            case 0x47: return "Akai";
            case 0x7D: return "Non-commercial";
            case 0x7E: return "Universal (non-realtime)";
            case 0x7F: return "Universal (realtime)";
            default: break;
        }
        if (s[1] == 0x00 && n >= 4)
        {
            const int id = (s[2] << 8) | s[3];
            switch (id)
            {
                case 0x000E: return "Alesis";
                case 0x2029: return "Novation";
                case 0x2032: return "Behringer";
                case 0x2033: return "Access";
                case 0x203C: return "Elektron";
                case 0x206B: return "Arturia";
                case 0x2109: return "Native Instruments";
                case 0x2076: return "Teenage Engineering";
                default: break;
            }
        }
        return {};
    }

    std::string identityReplyMaker (const uint8_t* b, int n)
    {
        if (n < 7 || b[0] != 0xF0 || b[1] != 0x7E || b[3] != 0x06 || b[4] != 0x02) return {};
        const uint8_t fake[4] = { 0xF0, b[5], (uint8_t) (n > 6 ? b[6] : 0), (uint8_t) (n > 7 ? b[7] : 0) };
        const auto who = manufacturerName (fake, 4);
        if (! who.empty()) return who;
        return b[5] == 0x00 && n > 7 ? "maker ID 00 " + toHex (b + 6, 2) : "maker ID " + toHex (b + 5, 1);
    }

    std::string toHex (const uint8_t* b, int n, int maxBytes)
    {
        static const char* digits = "0123456789ABCDEF";
        std::string out;
        const int shown = n > maxBytes ? maxBytes : n;
        out.reserve ((size_t) shown * 3 + 4);
        for (int i = 0; i < shown; ++i)
        {
            if (i) out += ' ';
            out += digits[b[i] >> 4];
            out += digits[b[i] & 15];
        }
        if (shown < n) out += " …";
        return out;
    }

    const char* categoryName (Category c)
    {
        switch (c)
        {
            case Category::notes:         return "Notes";
            case Category::controllers:   return "CC";
            case Category::program:       return "Program";
            case Category::pitchBend:     return "Pitch";
            case Category::aftertouch:    return "Aftertouch";
            case Category::sysEx:         return "SysEx";
            case Category::clock:         return "Clock";
            case Category::transport:     return "Transport";
            case Category::activeSensing: return "Active Sensing";
            case Category::other:         return "Other";
            case Category::count:         break;
        }
        return "";
    }

    std::string checkSysEx (const uint8_t* b, int n, bool truncatedCopy)
    {
        if (n < 2 || b[0] != 0xF0) return "Does not start with F0";
        if (! truncatedCopy && b[n - 1] != 0xF7) return "Missing F7 end byte";
        const int last = truncatedCopy ? n : n - 1;
        for (int i = 1; i < last; ++i)
            if (b[i] & 0x80) return "Status byte inside data at position " + std::to_string (i);
        return {};
    }

    Description describe (const uint8_t* b, int n, const DescribeOptions& o)
    {
        if (n <= 0) return make (MsgType::unknown, Category::other, "Empty");

        const uint8_t st = b[0];
        const int ch = (st & 0x0F) + 1;
        auto d1 = [&] { return n > 1 ? (int) b[1] : 0; };
        auto d2 = [&] { return n > 2 ? (int) b[2] : 0; };

        if (st < 0x80)
        {
            auto d = make (MsgType::unknown, Category::other, "Data");
            d.data = toHex (b, n);
            d.meaning = "Data byte without status (running status not resolved)";
            return d;
        }

        switch (st & 0xF0)
        {
            case 0x80:
            case 0x90:
            {
                const bool on = (st & 0xF0) == 0x90 && d2() > 0;
                auto d = make (on ? MsgType::noteOn : MsgType::noteOff, Category::notes, on ? "Note On" : "Note Off", ch);
                d.data = noteName (d1(), o.middleCOctave) + (on ? "  vel " + std::to_string (d2()) : std::string());
                if ((st & 0xF0) == 0x90 && d2() == 0) d.meaning = "Note On with velocity 0 = Note Off";
                else if (d1() == 60) d.meaning = "Middle C";
                return d;
            }
            case 0xA0:
            {
                auto d = make (MsgType::polyAftertouch, Category::aftertouch, "Poly Aftertouch", ch);
                d.data = noteName (d1(), o.middleCOctave) + " = " + std::to_string (d2());
                return d;
            }
            case 0xB0:
            {
                auto d = make (MsgType::controlChange, Category::controllers, "CC", ch);
                d.data = fmt ("%d = %d", d1(), d2());
                d.meaning = controllerName (d1());
                if (d1() == 64 || d1() == 65 || d1() == 66 || d1() == 67 || d1() == 68 || d1() == 69)
                    d.meaning += d2() >= 64 ? " (on)" : " (off)";
                return d;
            }
            case 0xC0:
            {
                auto d = make (MsgType::programChange, Category::program, "Program", ch);
                d.data = std::to_string (d1());
                d.meaning = fmt ("Program %d (counting from 1)", d1() + 1);
                return d;
            }
            case 0xD0:
            {
                auto d = make (MsgType::channelPressure, Category::aftertouch, "Aftertouch", ch);
                d.data = std::to_string (d1());
                d.meaning = "Channel pressure";
                return d;
            }
            case 0xE0:
            {
                auto d = make (MsgType::pitchBend, Category::pitchBend, "Pitch Bend", ch);
                const int v = ((d2() << 7) | d1()) - 8192;
                d.data = (v > 0 ? "+" : "") + std::to_string (v);
                const double st2 = (double) v / 8192.0 * o.pitchBendRangeSemitones;
                char buf[64];
                std::snprintf (buf, sizeof buf, "%+.2f semitones at ±%d", st2, o.pitchBendRangeSemitones);
                d.meaning = v == 0 ? "Centre" : buf;
                return d;
            }
            default: break;
        }

        switch (st)
        {
            case 0xF0:
            {
                auto d = make (MsgType::sysEx, Category::sysEx, "SysEx");
                d.data = toHex (b, n, 12);
                const auto maker = manufacturerName (b, n);
                if (n >= 6 && b[1] == 0x7E && b[3] == 0x06 && b[4] == 0x01) d.meaning = "Identity Request";
                else if (n >= 6 && b[1] == 0x7E && b[3] == 0x06 && b[4] == 0x02)
                {
                    d.meaning = "Identity Reply";
                    if (n > 6)
                    {
                        uint8_t fake[4] = { 0xF0, b[5], (uint8_t) (n > 6 ? b[6] : 0), (uint8_t) (n > 7 ? b[7] : 0) };
                        const auto who = manufacturerName (fake, 4);
                        if (! who.empty()) d.meaning += " · " + who;
                    }
                }
                else d.meaning = maker.empty() ? "Unknown manufacturer" : maker;
                d.meaning += fmt (" · %d bytes", n);
                return d;
            }
            case 0xF1: { auto d = make (MsgType::mtcQuarterFrame, Category::clock, "MTC Quarter Frame"); d.data = std::to_string (d1()); return d; }
            case 0xF2:
            {
                auto d = make (MsgType::songPosition, Category::transport, "Song Position");
                const int beats16 = (d2() << 7) | d1();
                d.data = std::to_string (beats16);
                d.meaning = fmt ("Bar %d, 16th %d (4/4)", beats16 / 16 + 1, beats16 % 16 + 1);
                return d;
            }
            case 0xF3: { auto d = make (MsgType::songSelect, Category::transport, "Song Select"); d.data = std::to_string (d1()); return d; }
            case 0xF6: return make (MsgType::tuneRequest, Category::other, "Tune Request");
            case 0xF8: { auto d = make (MsgType::clock, Category::clock, "Clock"); d.meaning = "24 per quarter note"; return d; }
            case 0xFA: return make (MsgType::start, Category::transport, "Start");
            case 0xFB: return make (MsgType::continue_, Category::transport, "Continue");
            case 0xFC: return make (MsgType::stop, Category::transport, "Stop");
            case 0xFE: { auto d = make (MsgType::activeSensing, Category::activeSensing, "Active Sensing"); d.meaning = "Device heartbeat"; return d; }
            case 0xFF: return make (MsgType::reset, Category::other, "System Reset");
            default: break;
        }

        auto d = make (MsgType::unknown, Category::other, "Undefined");
        d.data = toHex (b, n);
        return d;
    }
}
