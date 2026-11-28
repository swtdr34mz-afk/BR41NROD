#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Analyzers.h"
#include "Describe.h"
#include "EventLog.h"
#include "MidiEngine.h"
#include "SwtdTheme.h"

#include <array>
#include <map>

namespace swtd::mididoc
{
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

        juce::TextButton copyButton { "Copy hex" }, resendButton { juce::String::fromUTF8 ("Send to output…") };

    private:
        bool hasEvent = false;
        MidiEvent event;
        Description desc;
        juce::String timeText, portName, sysexProblem;
    };

    class MainComponent : public juce::Component,
                          private juce::Timer,
                          private juce::TableListBoxModel
    {
    public:
        explicit MainComponent (juce::PropertiesFile& settings);
        ~MainComponent() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress&) override;

        void saveSettings();

    private:
        struct Row { MidiEvent event; Description desc; };

        // Timer: pulls events from the engine 30 times per second.
        void timerCallback() override;
        void addEvent (const MidiEvent& e);
        bool passesFilter (const Description& d) const;
        void rebuildView();
        void updateFilterButtons();
        void doPanic();
        void showSettingsMenu();
        void showStuckNotesMenu();
        void showResendMenu();
        juce::String formatTime (double ms) const;
        juce::String portName (int index) const;

        // TableListBoxModel
        int getNumRows() override;
        void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
        void paintCell (juce::Graphics&, int row, int col, int w, int h, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;

        juce::PropertiesFile& settings;
        swtd::LookAndFeel lnf { swtd::colours::good };
        MidiEngine engine;

        EventLog log { 20000 };
        std::vector<Row> rows;
        static constexpr size_t maxRows = 20000;
        std::vector<MidiEvent> incoming;

        StuckNoteTracker stuckNotes;
        std::map<uint16_t, ClockAnalyzer> clocks;
        std::array<double, 16> channelActivity {};

        std::array<bool, (size_t) Category::count> showCategory {};
        DescribeOptions describeOptions;
        bool paused = false, hexView = false;
        double wallClockOffsetMs = 0;
        std::vector<MidiEngine::PortView> portCache;

        PortList portList;
        juce::TableListBox table { "Monitor", this };
        Inspector inspector;
        juce::OwnedArray<juce::TextButton> filterButtons;
        juce::TextButton pauseButton { "Pause" }, clearButton { "Clear" }, panicButton { "PANIC" },
                         settingsButton { "Settings" }, stuckButton;
        juce::String statusText, clockText;
        int stuckCount = 0;
        double panicFlashUntil = 0;

        juce::Rectangle<int> headerArea, statusArea, filterArea, ledArea;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}
