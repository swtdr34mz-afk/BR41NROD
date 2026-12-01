#pragma once
// The app's brain on the message thread: session, song changes, live controls, learn mode,
// diagnostics state, saving. UI pages read from here and call into it.

#include <juce_gui_basics/juce_gui_basics.h>

#include "Analyzers.h"
#include "Describe.h"
#include "EventLog.h"
#include "Lang.h"
#include "MidiEngine.h"
#include "RemoteServer.h"
#include "Session.h"
#include "ShowRecorder.h"

#include <array>
#include <map>
#include <set>

namespace swtd::br41nrod
{
    class AppCore : public juce::ChangeBroadcaster, private juce::Timer
    {
    public:
        explicit AppCore (juce::PropertiesFile& settings);
        ~AppCore() override;

        juce::PropertiesFile& settings;
        MidiEngine engine;
        Session session;
        DescribeOptions describeOptions;
        ShowRecorder recorder;
        RemoteServer remote;

        // Diagnostics (filled from incoming MIDI)
        EventLog log { 20000 };
        StuckNoteTracker stuckNotes;
        std::map<uint16_t, ClockAnalyzer> clocks;
        std::array<double, 16> channelActivity {};
        std::array<int, 128> keysDown {};     // how many inputs currently hold each note
        std::vector<MidiEngine::PortView> ports;
        double now = 0;

        // Called every tick (30 per second) with the events that just arrived.
        std::function<void (const std::vector<MidiEvent>&)> onEvents;
        std::function<void (const juce::String& message)> onNotice;   // short status messages
        std::vector<std::function<void (const std::vector<MidiEvent>&)>> eventTaps;   // more listeners (soundcheck)

        // ---- Session ----------------------------------------------------------------
        void sessionChanged (bool rebuild = true);   // rebuilds routing/clock and saves soon
        void selectSong (int index);
        void nextSong()     { selectSong (session.currentSong + 1); }
        void previousSong() { selectSong (session.currentSong - 1); }
        void setSongTempo (double bpm);
        void tapTempo();
        void startStop();
        void stopAll();
        int panic();
        void setKeepAwake (bool);
        void performAction (Action a, const juce::String& param);
        void setRecording (bool);

        // ---- Groove (shuffle / feel of the master clock, per song) -------------------
        void applyGroove();                                   // after changing session.song().groove
        bool loadGroove (const juce::File& midiOrAudio, juce::String& message);   // into the current song
        static Groove makeGroove (const GrooveSettings&);
        static juce::String grooveLabel (const GrooveSettings&);

        // ---- Phone remote -----------------------------------------------------------
        void setPhoneRemote (bool);
        void newPhoneKey();                    // old links stop working
        bool isPhoneRemoteOn() const { return remote.isRunning(); }

        bool exportSetlist (const juce::File&);
        bool importSetlist (const juce::File&, juce::String& error);
        juce::File sessionFile() const;

        // ---- Learn ------------------------------------------------------------------
        // The next note-on or CC from any input is handed to the callback (once).
        void beginLearn (std::function<void (int port, bool isNote, int channel, int number)> cb);
        void cancelLearn() { learnCallback = nullptr; }
        bool isLearning() const { return learnCallback != nullptr; }

        // ---- Lookups ----------------------------------------------------------------
        juce::String portName (int index) const;
        juce::StringArray inputNames() const;
        juce::StringArray outputNames() const;   // online outputs plus remembered devices
        bool isOutputOnline (const juce::String& name) const;
        std::vector<juce::String> lostDevices() const;   // rig devices that dropped out during this session
        int heldNoteWarnings() const;

       #if BR41NROD_SELFTEST
        // Test builds only (never in releases): a simulated rig for screenshots and the promo video.
        bool demo = false;
        std::set<juce::String> demoLost;
        std::map<juce::String, double> demoActivity;
        void demoPatchPorts();
       #endif

    private:
        void timerCallback() override;
        void rebuildRouting();
        void handleLiveControls (const MidiEvent& e);
        void portsChanged();

        TapTempo tap;
        std::function<void (int, bool, int, int)> learnCallback;
        std::array<std::array<uint8_t, 128>, 16> lastCc {};
        std::set<juce::String> seenOnline;
        int saveCountdown = -1;
        int remoteCountdown = 0;
        void handleRemote (const juce::String& action, double value);

        // SYNC0P hand-over: clock offsets measured by SYNC0P (see checkSync0p)
        void checkSync0p();
        int sync0pCountdown = 15;
        juce::Time sync0pSeen;
        juce::String remoteState() const;
    };
}
