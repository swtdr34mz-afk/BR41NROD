#include "ShowRecorder.h"

#include <cmath>

namespace swtd::br41nrod
{
    ShowRecorder::ShowRecorder() = default;

    ShowRecorder::~ShowRecorder() { finish(); }

    juce::File ShowRecorder::folder() const
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("BR41NROD Recordings");
    }

    void ShowRecorder::setEnabled (bool b)
    {
        if (! b) finish();
        enabled = b;
    }

    void ShowRecorder::songChanged (int index, const juce::String& name, double newBpm)
    {
        finish();
        songIndex = index;
        songName = name;
        bpm = newBpm;
    }

    void ShowRecorder::tempoChanged (double newBpm, double nowMs)
    {
        bpm = newBpm;
        if (taking && (tempo.empty() || std::abs (tempo.back().bpm - newBpm) > 0.001))
        {
            if (! tempo.empty() && nowMs - tempo.back().timeMs < 1.0) tempo.back().bpm = newBpm;
            else tempo.push_back ({ nowMs, newBpm });
        }
    }

    void ShowRecorder::feed (const MidiEvent& e, const juce::String& portName, double barStartMs)
    {
        if (! enabled || e.direction != Direction::in || e.size < 2 || e.size > 3) return;
        const uint8_t st = e.bytes[0];
        if (st < 0x80 || st >= 0xF0) return;   // channel messages only: no clock, no sensing, no SysEx

        if (! taking)
        {
            const bool isNoteOn = (st & 0xF0) == 0x90 && e.size == 3 && e.bytes[2] > 0;
            if (! isNoteOn) return;   // takes start with a note, not with a stray controller

            taking = true;
            startMs = juce::jmin (barStartMs, e.timeMs);
            if (e.timeMs - startMs > 8000.0) startMs = e.timeMs;   // bar grid makes no sense this far back
            lastFlushMs = e.timeMs;
            tracks.clear();
            trackOf.clear();
            tempo = { { startMs, bpm } };

            const auto now = juce::Time::getCurrentTime();
            auto dir = folder().getChildFile (now.formatted ("%Y-%m-%d"));
            dir.createDirectory();
            const auto base = now.formatted ("%H-%M ") + juce::String (songIndex + 1).paddedLeft ('0', 2) + " "
                              + juce::File::createLegalFileName (songName.isEmpty() ? juce::String ("Song") : songName);
            current = dir.getNonexistentChildFile (base, ".mid", false);
        }

        auto it = trackOf.find (portName);
        if (it == trackOf.end())
        {
            it = trackOf.emplace (portName, tracks.size()).first;
            tracks.push_back ({ portName.toStdString(), {} });
            tracks.back().events.reserve (4096);
        }
        RecordedEvent r;
        r.timeMs = e.timeMs;
        r.size = (uint8_t) e.size;
        for (uint32_t i = 0; i < e.size; ++i) r.bytes[i] = e.bytes[i];
        auto& evs = tracks[it->second].events;
        if (! evs.empty() && evs.back().timeMs > r.timeMs) r.timeMs = evs.back().timeMs;   // keep sorted
        evs.push_back (r);
        lastEventMs = e.timeMs;
        dirty = true;
    }

    void ShowRecorder::tick (double nowMs)
    {
        if (! taking) return;
        if (nowMs - lastEventMs > 60000.0) { finish(); return; }   // a minute of silence ends the take
        if (dirty && nowMs - lastFlushMs > 10000.0) { write (false); lastFlushMs = nowMs; }
    }

    bool ShowRecorder::write (bool final)
    {
        if (current == juce::File()) return false;
        const double end = lastEventMs + 500.0;
        const auto title = juce::String (songIndex + 1).paddedLeft ('0', 2) + " " + songName;
        const auto bytes = writeMidiFile (title.toStdString(), tracks, tempo, startMs, end);

        // Write next to the target and swap, so a crash never leaves half a file.
        juce::TemporaryFile tmp (current);
        if (! tmp.getFile().replaceWithData (bytes.data(), bytes.size()) || ! tmp.overwriteTargetFileWithTemporary())
            return false;
        dirty = false;
        if (final) { last = current; ++saved; if (onSaved) onSaved (current); }
        return true;
    }

    void ShowRecorder::finish()
    {
        if (! taking) return;
        write (true);
        taking = false;
        tracks.clear();
        trackOf.clear();
        current = juce::File();
    }
}
