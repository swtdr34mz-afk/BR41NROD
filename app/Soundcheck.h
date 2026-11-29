#pragma once
// Soundcheck assistant: walks through every device of the rig before the show.
//  1. Connected   - is the port there and open?
//  2. Answers     - sends a MIDI Identity Request; many synths reply with their maker.
//                   If our own message comes straight back on an input, there is a MIDI loop.
//  3. Sound       - plays a short test (chord for synths, kick/snare/hat for drum machines).
//                   You confirm with "Heard it" / "Silent".
//  4. Channel     - zones and program changes that use a different channel than the device.
//  5. Clock       - devices that should follow the tempo but get no clock, second clocks.
// Plus a show checklist (keep awake, power, recorder, phone, held notes).

#include "AppCore.h"

namespace swtd::br41nrod
{
    enum class Level { unknown, ok, info, warn, bad };

    struct DeviceCheck
    {
        juce::String name, role;
        int channel = 1;
        bool inRig = false;              // has settings in the session
        bool running = false, done = false;

        Level connected = Level::unknown;
        Level answers = Level::unknown;  juce::String answerText;
        Level sound = Level::unknown;    juce::String soundText;
        int heard = 0;                   // 1 heard, -1 silent, 0 not confirmed
        bool askHeard = false;           // test sound played, waiting for "Heard it / Silent"
        Level channelLevel = Level::unknown; juce::String channelText;
        Level clock = Level::unknown;    juce::String clockText;
        struct Note { juce::String text; bool warn = false; bool fromRun = false; };
        std::vector<Note> notes;         // details, one line each (fromRun = found while running, kept by refresh)

        Level overall() const;
    };

    struct ShowItem { juce::String title, detail; Level level = Level::unknown; };

    class Soundcheck : private juce::Timer
    {
    public:
        explicit Soundcheck (AppCore&);
        ~Soundcheck() override;

        void runAll();
        void runOne (int deviceIndex);
        void cancel();
        bool isRunning() const { return current >= 0; }
        int currentDevice() const { return current; }

        void setHeard (int deviceIndex, bool heard);
        void refresh();                         // re-read devices and redo the static checks

        std::vector<DeviceCheck> devices;
        std::vector<ShowItem> showChecklist() const;
        int problems() const;                   // warnings + errors over devices and checklist
        bool hasRun() const { return everRun; }

        std::function<void()> onChange;

    private:
        void timerCallback() override;
        void incoming (const std::vector<MidiEvent>&);
        void startDevice();
        void analyse (DeviceCheck&) const;
        void finishDevice();
        static void dropRunNotes (DeviceCheck&);
        void sendTestNotes();

        AppCore& core;
        int current = -1;
        bool runningAll = false, everRun = false;
        double phaseStart = 0;
        int phase = 0;
        struct Pending { double at; int port; juce::MidiMessage msg; };
        std::vector<Pending> pending;
        std::vector<int> testNotes;
        int testChannel = 1, testPort = -1;
        bool sawEcho = false, sawNoteEcho = false;
        juce::String echoInput, replyInput, replyMaker;
    };
}
