#pragma once
// Monitor tab: live log of everything that arrives, port list, inspector, diagnostics strip.

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppCore.h"
#include "SwtdTheme.h"

namespace swtd::br41nrod
{
    juce::Colour colourFor (const Description& d);

    // Left column: inputs and outputs with activity LEDs. Click a row to switch a port on or off.
    class PortList : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        std::function<void (int portIndex, bool enable)> onToggle;

        void setPorts (std::vector<MidiEngine::PortView> p, double now) { ports = std::move (p); nowMs = now; repaint(); }
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

    private:
        struct Hit { juce::Rectangle<int> area; int index; bool enabled; juce::String tip; };
        std::vector<MidiEngine::PortView> ports;
        std::vector<Hit> hits;
        double nowMs = 0;
    };

    // Right column: everything about the selected message.
    class Inspector : public juce::Component
    {
    public:
        Inspector();
        void show (const MidiEvent* e, const Description* d, const juce::String& timeText, const juce::String& portName);
        void paint (juce::Graphics&) override;
        void resized() override;

        juce::TextButton copyButton { TR ("Copy hex") }, resendButton { TR ("Send to output…") };

    private:
        bool hasEvent = false;
        MidiEvent event;
        Description desc;
        juce::String timeText, portName, sysexProblem;
    };

    class MonitorPage : public juce::Component,
                        private juce::TableListBoxModel,
                        private juce::Timer
    {
    public:
        explicit MonitorPage (AppCore&);
        ~MonitorPage() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void addEvents (const std::vector<MidiEvent>& events);
        void addSentEvent (const MidiEvent& e);
        void setPaused (bool);
        void showSettingsMenu (juce::Component& target);

    private:
        struct Row { MidiEvent event; Description desc; };

        void timerCallback() override;
        void addEvent (const MidiEvent& e);
        bool passesFilter (const Description& d) const { return showCategory[(size_t) d.category]; }
        void rebuildView();
        void saveSettings();
        void showStuckNotesMenu();
        void showResendMenu();
        juce::String formatTime (double ms) const;

        int getNumRows() override;
        void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
        void paintCell (juce::Graphics&, int row, int col, int w, int h, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;

        AppCore& core;
        std::vector<Row> rows;
        static constexpr size_t maxRows = 20000;
        std::array<bool, (size_t) Category::count> showCategory {};
        bool paused = false, hexView = false, pendingUpdate = false, wasFollowing = true;
        double wallClockOffsetMs = 0;

        PortList portList;
        juce::TableListBox table { "Monitor", this };
        Inspector inspector;
        juce::OwnedArray<juce::TextButton> filterButtons;
        juce::TextButton pauseButton { TR ("Pause") }, clearButton { TR ("Clear") }, stuckButton;
        bool hasClock = false;
        juce::String statusText, clockText;
        int stuckCount = -1;
        juce::Rectangle<int> filterArea, statusArea, ledArea;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonitorPage)
    };
}
