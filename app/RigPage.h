#pragma once
// Rig tab: the laptop as hub. Setlist on the left, one tile per device in the middle,
// master clock and show safety on the right.

#include "AppCore.h"
#include "Widgets.h"

namespace swtd::br41nrod
{
    class DeviceTile : public juce::Component
    {
    public:
        DeviceTile (AppCore&, const juce::String& portName);
        void refresh();                 // re-read values from the session
        void paint (juce::Graphics&) override;
        void resized() override;
        const juce::String portName;

    private:
        AppCore& core;
        juce::ComboBox role;
        Stepper channel { TR ("Channel"), 1, 16, 1 }, program { TR ("Program"), 0, 128, 0 }, offset { TR ("Clock offset"), -500, 500, 0 };   // tenths of a millisecond
        juce::TextButton clockButton, muteButton, notesOffButton { TR ("Notes off") };
        ProgramChange* programEntry (bool create);
    };

    // QR code for a link, dark modules on a light card (what every phone camera reads).
    class QrView : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        void setText (const juce::String&);
        void paint (juce::Graphics&) override;
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick(); }
    private:
        juce::String text;
        std::vector<std::vector<bool>> modules;
    };

    // Phone remote: on/off, QR code, link and how many phones are connected.
    class PhonePanel : public juce::Component
    {
    public:
        explicit PhonePanel (AppCore&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh();
        static constexpr int fullHeight = 168, compactHeight = 78;
        void showBigQr();
        void closeBigQr() { if (bigBox != nullptr) bigBox->dismiss(); }

    private:
        juce::Component::SafePointer<juce::CallOutBox> bigBox;
        AppCore& core;
        juce::TextButton toggle, bigQr { TR ("Show QR code") };
        QrView qr;
        juce::String shownUrl;
    };

    class RigPage : public juce::Component, private juce::ListBoxModel, private juce::Timer, private juce::ChangeListener
    {
    public:
        explicit RigPage (AppCore&);
        ~RigPage() override;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        // songs list
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;

        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void rebuildTiles();
        void renameSong();

        AppCore& core;

        // Setlist
        juce::ListBox songs { "Songs", this };
        juce::TextButton addSong { TR ("+ Song") }, dupSong { TR ("Duplicate") }, renameButton { TR ("Rename") }, deleteSong { TR ("Delete") },
                         upButton { juce::String::fromUTF8 ("▲") }, downButton { juce::String::fromUTF8 ("▼") },
                         prevButton { TR ("◀ Prev") }, nextButton { TR ("Next song ▶") };

        // Devices
        juce::Viewport viewport;
        juce::Component tileHolder;
        juce::OwnedArray<DeviceTile> tiles;
        juce::StringArray tileNames;

        // Clock
        juce::TextButton minus { juce::String::fromUTF8 ("−") }, tapButton { TR ("TAP") }, plus { "+" },
                         nudgeBack { juce::String::fromUTF8 ("◀") }, nudgeFwd { juce::String::fromUTF8 ("▶") },
                         startButton { TR ("▶ Start all") }, stopButton { TR ("■ Stop all") },
                         whileStopped;
        // Groove
        LabelledCombo grooveBox { TR ("Groove") };
        Stepper swing { TR ("Swing"), 50, 75, 58 }, grooveAmount { TR ("Amount"), 0, 100, 100 };
        std::unique_ptr<juce::FileChooser> grooveChooser;
        void refreshGroove();
        void loadGrooveFile();
    public:
        PhonePanel phone { core };
    private:

        // Safety
        juce::TextButton keepAwake;
        juce::String batteryText;
        bool onBattery = false;

        juce::Rectangle<int> setlistArea, devicesArea, clockArea, bpmArea, beatArea, safetyArea, safetyInfo;
        int batteryCountdown = 0;
    };
}
