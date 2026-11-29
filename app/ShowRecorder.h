#pragma once
// Show recorder: everything played on the controllers is kept as MIDI, one .mid file per song.
// Files go to Documents/BR41NROD Recordings/<date>/. A take starts with the first note after a
// song change and ends at the next song change, after a minute of silence, or when the app quits.
// While a take runs it is written to disk every 10 seconds, so a crash costs at most that much.

#include <juce_core/juce_core.h>

#include "MidiEvent.h"
#include "MidiFile.h"

#include <map>

namespace swtd::br41nrod
{
    class ShowRecorder
    {
    public:
        ShowRecorder();
        ~ShowRecorder();

        void setEnabled (bool shouldRecord);
        bool isEnabled() const { return enabled; }
        bool isTaking() const { return taking; }
        double takeSeconds (double nowMs) const { return taking ? (nowMs - startMs) / 1000.0 : 0.0; }

        // Message thread. `barStartMs` lines the take up with the master clock's bars (or = event time).
        void feed (const MidiEvent& e, const juce::String& portName, double barStartMs);
        void songChanged (int songIndex, const juce::String& songName, double bpm);
        void tempoChanged (double bpm, double nowMs);
        void tick (double nowMs);     // ~30x per second: silence timeout and periodic saving
        void finish();                // write the take now and end it

        juce::File folder() const;
        juce::File lastFile() const { return last; }
        int takesSaved() const { return saved; }

        std::function<void (const juce::File&)> onSaved;

    private:
        bool write (bool final);

        bool enabled = false, taking = false;
        int songIndex = 0;
        juce::String songName;
        double bpm = 120.0;
        double startMs = 0, lastEventMs = 0, lastFlushMs = 0;
        std::vector<RecordedTrack> tracks;
        std::map<juce::String, size_t> trackOf;
        std::vector<TempoPoint> tempo;
        juce::File current, last;
        int saved = 0;
        bool dirty = false;
    };
}
