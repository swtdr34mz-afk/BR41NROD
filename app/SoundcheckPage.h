#pragma once
// Soundcheck tab: one row per device with five checks, the show checklist on the right.

#include "Soundcheck.h"
#include "Widgets.h"

namespace swtd::br41nrod
{
    class CheckRow : public juce::Component
    {
    public:
        CheckRow (Soundcheck&, int index);
        void paint (juce::Graphics&) override;
        void resized() override;
        void update();
        static int heightFor (const DeviceCheck&);

    private:
        Soundcheck& check;
        const int index;
        juce::TextButton heard { TR ("Heard it") }, silent { TR ("Silent") }, again { TR ("Test") };
        std::array<juce::Rectangle<int>, 5> cells;
    };

    class SoundcheckPage : public juce::Component, private juce::Timer, private juce::ChangeListener
    {
    public:
        explicit SoundcheckPage (AppCore&);
        ~SoundcheckPage() override;
        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

        Soundcheck check;

    private:
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void rebuild();
        void layoutRows();

        AppCore& core;
        juce::TextButton runButton { TR ("RUN SOUNDCHECK") }, stopButton { TR ("Stop") };
        juce::Viewport view;
        juce::Component holder;
        juce::OwnedArray<CheckRow> rows;
        juce::StringArray rowNames;
        juce::Rectangle<int> listArea, sideArea, introArea;
        int slow = 0;
    };

    juce::Colour levelColour (Level);
}
