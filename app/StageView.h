#pragma once
// Stage mode: red on black so your eyes stay used to the dark, huge type, huge buttons,
// lock against stray clicks (hold L for 2 seconds), loud warning when a device drops out.

#include "AppCore.h"
#include "SwtdTheme.h"

namespace swtd::br41nrod
{
    class BigButton : public juce::Component
    {
    public:
        BigButton (juce::String t, bool filled = false, bool strong = false) : text (std::move (t)), solid (filled), emphasis (strong) {}
        std::function<void()> onClick;
        juce::String text;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { pressed = true; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            pressed = false; repaint();
            if (isEnabled() && getLocalBounds().contains (e.getPosition()) && onClick) onClick();
        }
    private:
        bool solid, emphasis, pressed = false;
    };

    class StageView : public juce::Component, private juce::Timer
    {
    public:
        explicit StageView (AppCore&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void setLocked (bool);
        bool isLocked() const { return locked; }
        std::function<void()> onLeave;

        static inline const juce::Colour red { 0xffff5a4e }, dim { 0xffcc4e45 }, line { 0xff3a100e }, dark { 0xff1e0807 };

    private:
        void timerCallback() override;
        AppCore& core;
        BigButton prev { juce::String::fromUTF8 ("◀ PREV") }, next { juce::String::fromUTF8 ("NEXT SONG ▶"), false, true },
                  stop { juce::String::fromUTF8 ("■ STOP ALL") }, start { juce::String::fromUTF8 ("▶ START") },
                  panic { "PANIC", true }, leave { "Esc  leave" };
        bool locked = true;
        double lHeldSince = 0;
        bool lWasDown = false;
        int batteryCountdown = 0;
        juce::String batteryText;
        juce::Rectangle<int> topBar, alertArea, songArea, nextArea, rigArea;
    };
}
