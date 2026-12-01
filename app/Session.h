#pragma once
// Everything the user sets up for a gig: devices, setlist with songs (tempo, program changes,
// keyboard zones) and live controls. Stored as JSON. Ports are referenced by name, so a
// setup survives re-plugging and restarts.

#include <juce_core/juce_core.h>

#include "Arp.h"
#include "Routing.h"

#include <array>

#include <vector>

namespace swtd::br41nrod
{
    struct DeviceSettings
    {
        juce::String portName;          // output port
        juce::String role { "Synth" };  // Synth, Sampler, Drum machine, Sequencer, Other
        int channel = 1;
        bool clockOn = false;
        double clockOffsetMs = 0.0;
        bool muted = false;
    };

    struct ProgramChange
    {
        juce::String portName;
        int channel = 1;
        int program = 0;   // 0..127 as sent (shown as 1..128)
        int bankMsb = -1, bankLsb = -1;
    };

    struct Zone
    {
        juce::String name { "Zone" };
        juce::String srcPort;           // empty = any input
        juce::String dstPort;
        int srcChannel = 0, dstChannel = 0;
        int lowNote = 0, highNote = 127;
        int transpose = 0;
        int velMin = 1, velMax = 127;
        int velCurve = 0, fixedVelocity = 0;
        uint32_t passMask = Pass::performance;
        std::vector<CcMap> ccMaps;
        int chord = 0;                  // chordShape() index, 0 = single note
        ArpSettings arp;                // mode Off = notes play directly
    };

    struct GrooveSettings
    {
        enum Mode { straight = 0, shuffle8, shuffle16, feel };
        int mode = straight;
        int swing = 58;                 // shuffle, 50..75 %
        int amount = 100;               // feel, 0..100 %
        juce::String name;              // feel: the file it came from
        std::array<float, 16> offsets {};   // feel: per sixteenth
    };

    struct Song
    {
        juce::String name { "New song" };
        double bpm = 120.0;
        GrooveSettings groove;
        std::vector<ProgramChange> programs;
        std::vector<Zone> zones;
    };

    enum class Action { nextSong, previousSong, startStop, stopAll, panic, tapTempo, muteDevice };
    juce::String actionName (Action a);

    struct LiveControl
    {
        juce::String srcPort;           // empty = any input
        bool isNote = true;
        int channel = 0;                // 0 = any
        int number = 0;
        Action action = Action::nextSong;
        juce::String param;             // device port name for muteDevice
        bool block = true;              // do not pass the message on to the synths
    };

    struct Session
    {
        juce::String setlistName { "My set" };
        std::vector<DeviceSettings> devices;
        std::vector<Song> songs { Song {} };
        int currentSong = 0;
        std::vector<LiveControl> controls;
        bool clockWhileStopped = true;
        bool keepAwake = true;

        DeviceSettings& device (const juce::String& portName);           // creates if missing
        const DeviceSettings* findDevice (const juce::String& portName) const;
        Song& song() { return songs[(size_t) juce::jlimit (0, (int) songs.size() - 1, currentSong)]; }
        const Song& song() const { return songs[(size_t) juce::jlimit (0, (int) songs.size() - 1, currentSong)]; }

        juce::var toVar() const;
        static Session fromVar (const juce::var&);

        bool save (const juce::File&) const;
        static bool load (const juce::File&, Session& out, juce::String& error);
    };

    juce::String noteNameJ (int note, int middleCOctave = 3);
}
