#pragma once
// Main window content: header (brand, song, master clock, rig status, stage mode, panic),
// tabs (Rig, Zones, Monitor) and the stage overlay.

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppCore.h"
#include "SwtdKofi.h"   /* (a copy of swtd-common's) */
#include "MonitorPage.h"
#include "RigPage.h"
#include "SoundcheckPage.h"
#include "StageView.h"
#include "Widgets.h"
#include "ZonesPage.h"

namespace swtd::br41nrod
{
    class MainComponent : public juce::Component, private juce::Timer, private juce::ChangeListener
    {
    public:
        explicit MainComponent (juce::PropertiesFile& settings);
        std::function<void()> onLanguageChanged;   // the window rebuilds the interface
        ~MainComponent() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        enum class Tab { rig, zones, soundcheck, monitor };
        static constexpr int numTabs = 4;
        void showTab (Tab);
        void setStageMode (bool);
        void showMenu();
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint (headerArea); }

        swtd::LookAndFeel lnf { swtd::colours::good };
        AppCore core;
        RigPage rig { core };
        ZonesPage zones { core };
        SoundcheckPage soundcheck { core };
        MonitorPage monitor { core };
        StageView stage { core };
        juce::TooltipWindow tooltips { this, 600 };

        Tab tab = Tab::rig;
        swtd::KofiButton kofi;
        juce::TextButton menuButton { TR ("Menu") }, stageButton { TR ("STAGE MODE") }, panicButton { TR ("PANIC") }, recButton { "REC" };
        void updateRecButton();
        juce::String notice;
        double noticeUntil = 0;
        std::unique_ptr<juce::FileChooser> chooser;

        juce::Rectangle<int> headerArea, navArea, contentArea;
        std::array<juce::Rectangle<int>, numTabs> tabAreas;
        juce::Rectangle<int> songBox, clockBox, rigBox;
       #if BR41NROD_SELFTEST
        juce::String demoScene;
        double demoStart = 0;
        int demoStep = 0;
       #endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}
