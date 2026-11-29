#pragma once
// Zones tab: split and layer one controller across several devices for the current song,
// plus live controls (pads, pedals, buttons that drive the app).

#include "AppCore.h"
#include "Widgets.h"

namespace swtd::br41nrod
{
    juce::Colour zoneColour (int index);

    class KeyboardView : public juce::Component
    {
    public:
        explicit KeyboardView (AppCore& c) : core (c) {}
        void paint (juce::Graphics&) override;
        static constexpr int firstNote = 24, lastNote = 108;   // C0 .. C7 (C3 = middle C)
    private:
        AppCore& core;
    };

    class ZoneRow : public juce::Component
    {
    public:
        ZoneRow (AppCore&, int zoneIndex);
        void paint (juce::Graphics&) override;
        void resized() override;
        static constexpr int height = 226;
        void updateLed();

    private:
        Zone& zone();
        void changed (bool rebuild = true);
        AppCore& core;
        const int index;

        juce::TextEditor name, ccMaps;
        juce::ComboBox src, srcCh, dst, dstCh;
        Stepper low { TR ("Low key"), 0, 127, 0 }, high { TR ("High key"), 0, 127, 127 }, transpose { TR ("Transpose"), -48, 48, 0 },
                velMin { TR ("Vel min"), 1, 127, 1 }, velMax { TR ("Vel max"), 1, 127, 127 }, curve { TR ("Vel curve"), -100, 100, 0 },
                fixed { TR ("Fixed vel"), 0, 127, 0 };
        juce::TextButton learn { TR ("Learn range") }, remove { juce::String::fromUTF8 ("✕") };
        juce::OwnedArray<juce::TextButton> passButtons;

        // One-finger chords and arpeggiator
        LabelledCombo chord { TR ("Chord") }, arpMode { TR ("Arpeggiator") }, arpRate { TR ("Rate (synced)") };
        Stepper octaves { TR ("Octaves"), 1, 4, 1 }, gate { TR ("Gate"), 5, 100, 50 };
        juce::TextButton latch;
        bool ledOn = false;
        void updateArpEnablement();
    };

    class ControlRow : public juce::Component
    {
    public:
        ControlRow (AppCore&, int controlIndex);
        void paint (juce::Graphics&) override;
        void resized() override;
        static constexpr int height = 78;
    private:
        AppCore& core;
        const int index;
        juce::ComboBox action, param;
        juce::TextButton block, remove { juce::String::fromUTF8 ("✕") };
    };

    class ZonesPage : public juce::Component, private juce::ChangeListener, private juce::Timer
    {
    public:
        explicit ZonesPage (AppCore&);
        ~ZonesPage() override;
        void scrollToZone (int i) { if (i >= 0 && i < zoneRows.size()) zoneView.setViewPosition (0, zoneRows[i]->getY()); }
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void rebuild();
        juce::String signature() const;

        AppCore& core;
        KeyboardView keyboard;
        juce::Viewport zoneView, controlView;
        juce::Component zoneHolder, controlHolder;
        juce::OwnedArray<ZoneRow> zoneRows;
        juce::OwnedArray<ControlRow> controlRows;
        juce::TextButton addZone { TR ("+ Zone") }, copyZones { TR ("Copy from previous song") }, learnControl { TR ("+ Learn control") };
        juce::String lastSignature;
        juce::Rectangle<int> keyboardArea, zonesArea, controlsArea;
    };
}
