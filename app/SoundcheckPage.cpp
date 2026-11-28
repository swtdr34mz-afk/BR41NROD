#include "SoundcheckPage.h"

namespace swtd::br41nrod
{
    using namespace swtd::colours;

    juce::Colour levelColour (Level l)
    {
        switch (l)
        {
            case Level::ok:   return good;
            case Level::info: return blue;
            case Level::warn: return warn;
            case Level::bad:  return danger;
            case Level::unknown:
            default:          return textOff;
        }
    }

    static const char* cellNames[] = { "Connected", "Answers", "Sound", "Channel", "Clock" };

    // =====================================================================================

    CheckRow::CheckRow (Soundcheck& c, int i) : check (c), index (i)
    {
        stylePrimary (heard);
        heard.onClick = [this] { check.setHeard (index, true); };
        styleDanger (silent);
        silent.getProperties().set ("caps", false);
        silent.onClick = [this] { check.setHeard (index, false); };
        again.setTooltip ("Check only this device again");
        again.onClick = [this] { check.runOne (index); };
        for (auto* b : { &heard, &silent, &again }) addAndMakeVisible (b);
        update();
    }

    int CheckRow::heightFor (const DeviceCheck& d)
    {
        return 78 + juce::jmin (4, d.notes.size()) * 18 + (d.notes.isEmpty() ? 0 : 6);
    }

    void CheckRow::update()
    {
        if (! juce::isPositiveAndBelow (index, (int) check.devices.size())) return;
        const auto& d = check.devices[(size_t) index];
        const bool askHeard = d.done && d.connected == Level::ok && d.heard == 0 && d.sound == Level::info && d.soundText.startsWith ("Did you");
        heard.setVisible (askHeard);
        silent.setVisible (askHeard);
        again.setEnabled (! check.isRunning());
        repaint();
    }

    void CheckRow::resized()
    {
        auto r = getLocalBounds().reduced (14, 0).withHeight (78);
        auto right = r.removeFromRight (60);
        again.setBounds (right.withSizeKeepingCentre (60, 28));
        r.removeFromRight (10);
        auto nameArea = r.removeFromLeft (juce::jmin (220, r.getWidth() / 4));
        juce::ignoreUnused (nameArea);
        const int cw = r.getWidth() / 5;
        for (int i = 0; i < 5; ++i) cells[(size_t) i] = r.removeFromLeft (cw).reduced (6, 0);

        // "Heard it / Silent" sit in the Sound cell
        auto s = cells[2].withTrimmedTop (44).withHeight (24);
        heard.setBounds (s.removeFromLeft (s.getWidth() / 2 + 6).reduced (0, 0));
        s.removeFromLeft (4);
        silent.setBounds (s);
    }

    void CheckRow::paint (juce::Graphics& g)
    {
        if (! juce::isPositiveAndBelow (index, (int) check.devices.size())) return;
        const auto& d = check.devices[(size_t) index];
        auto bounds = getLocalBounds().toFloat();
        drawPanel (g, bounds);

        const auto ov = d.overall();
        if (d.running)
        {
            g.setColour (good.withAlpha (0.07f));
            g.fillRoundedRectangle (bounds.reduced (1.0f), 6.0f);
            g.setColour (goodEdge);
            g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.2f);
        }

        // name
        auto top = getLocalBounds().reduced (14, 0).withHeight (78);
        auto nameArea = top.withWidth (juce::jmin (220, (top.getWidth() - 70) / 4));
        drawLed (g, { (float) nameArea.getX() + 5.0f, (float) nameArea.getCentreY() - 8.0f }, 9.0f,
                 d.running ? good : levelColour (ov), d.running || d.done || ov != Level::unknown);
        auto n = nameArea.withTrimmedLeft (18);
        g.setColour (text);
        g.setFont (fonts::ui (15.0f, true));
        g.drawText (d.name, n.withTrimmedTop (18).withHeight (22), juce::Justification::centredLeft, true);
        g.setColour (label);
        g.setFont (fonts::ui (12.0f));
        g.drawText (d.role + juce::String::fromUTF8 (" · ch ") + juce::String (d.channel) + (d.inRig ? juce::String() : juce::String::fromUTF8 (" · new")),
                    n.withTrimmedTop (40).withHeight (18), juce::Justification::centredLeft, true);

        // the five checks
        const Level levels[] = { d.connected, d.answers, d.sound, d.channelLevel, d.clock };
        const juce::String texts[] = { d.connected == Level::ok ? juce::String ("Online") : d.connected == Level::bad ? juce::String ("Not found") : juce::String(),
                                       d.answerText, d.soundText, d.channelText, d.clockText };
        for (int i = 0; i < 5; ++i)
        {
            auto c = cells[(size_t) i];
            drawLabel (g, cellNames[i], c.withTrimmedTop (16).withHeight (14));
            const bool busy = d.running && levels[i] == Level::unknown && (i == 1 || i == 2);
            const auto col = busy ? warn : levelColour (levels[i]);
            drawLed (g, { (float) c.getX() + 4.0f, (float) c.getY() + 41.0f }, 7.0f, col, levels[i] != Level::unknown || busy);
            g.setColour (levels[i] == Level::unknown && ! busy ? textOff : text.withAlpha (0.92f));
            g.setFont (fonts::ui (12.5f));
            const bool hasButtons = i == 2 && heard.isVisible();
            g.drawFittedText (texts[i].isEmpty() ? juce::String::fromUTF8 ("—") : texts[i],
                              c.withTrimmedLeft (14).withTrimmedTop (33).withHeight (hasButtons ? 16 : 36),
                              juce::Justification::topLeft, hasButtons ? 1 : 2, 0.9f);
        }

        // details
        if (! d.notes.isEmpty())
        {
            auto notes = getLocalBounds().reduced (14, 0).withTrimmedTop (78).withTrimmedLeft (18);
            g.setColour (border.withAlpha (0.7f));
            g.fillRect (getLocalBounds().reduced (14, 0).withY (76).withHeight (1));
            g.setFont (fonts::ui (12.5f));
            for (int i = 0; i < juce::jmin (4, d.notes.size()); ++i)
            {
                const auto& t = d.notes[i];
                const bool isWarn = t.startsWith ("MIDI loop") || t.startsWith ("Zone") || t.startsWith ("Program") || t.startsWith ("A ");
                g.setColour (isWarn ? warn : textMuted);
                g.drawText ((isWarn ? juce::String::fromUTF8 ("▲  ") : juce::String::fromUTF8 ("·  ")) + t,
                            notes.removeFromTop (18), juce::Justification::centredLeft, true);
            }
        }
    }

    // =====================================================================================

    SoundcheckPage::SoundcheckPage (AppCore& c) : check (c), core (c)
    {
        stylePrimary (runButton);
        runButton.getProperties().set ("caps", true);
        runButton.setTooltip ("Checks every device: connection, identity, a test sound, channels and clock. Takes about 2 seconds per device.");
        runButton.onClick = [this] { check.runAll(); };
        stopButton.onClick = [this] { check.cancel(); };
        addAndMakeVisible (runButton);
        addChildComponent (stopButton);

        view.setViewedComponent (&holder, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);

        check.onChange = [this]
        {
            if (rowNames.size() != (int) check.devices.size()) rebuild();
            else { for (auto* r : rows) r->update(); layoutRows(); }
            runButton.setVisible (! check.isRunning());
            stopButton.setVisible (check.isRunning());
            repaint();
        };
        core.addChangeListener (this);
        rebuild();
        startTimerHz (4);
    }

    SoundcheckPage::~SoundcheckPage()
    {
        check.onChange = nullptr;
        core.removeChangeListener (this);
    }

    void SoundcheckPage::visibilityChanged()
    {
        if (isVisible() && ! check.isRunning()) check.refresh();
    }

    void SoundcheckPage::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        if (isShowing() && ! check.isRunning()) check.refresh();
    }

    void SoundcheckPage::timerCallback()
    {
        if (! isShowing()) return;
        if (++slow >= 8 && ! check.isRunning()) { slow = 0; check.refresh(); }   // devices plugged in or out
        repaint (sideArea);
    }

    void SoundcheckPage::rebuild()
    {
        rows.clear();
        rowNames.clear();
        for (int i = 0; i < (int) check.devices.size(); ++i)
        {
            auto* r = rows.add (new CheckRow (check, i));
            holder.addAndMakeVisible (r);
            rowNames.add (check.devices[(size_t) i].name);
        }
        keepKeysForApp (holder);
        layoutRows();
    }

    void SoundcheckPage::layoutRows()
    {
        const int w = view.getWidth() - view.getScrollBarThickness() - 2;
        int y = 0;
        for (int i = 0; i < rows.size() && i < (int) check.devices.size(); ++i)
        {
            const int h = CheckRow::heightFor (check.devices[(size_t) i]);
            rows[i]->setBounds (0, y, w, h);
            y += h + 10;
        }
        holder.setSize (juce::jmax (1, w), juce::jmax (1, y));
    }

    void SoundcheckPage::resized()
    {
        auto r = getLocalBounds().reduced (16);
        sideArea = r.removeFromRight (330);
        r.removeFromRight (16);
        introArea = r.removeFromTop (64);
        auto b = introArea.removeFromRight (200).withSizeKeepingCentre (200, 40);
        runButton.setBounds (b);
        stopButton.setBounds (b);
        r.removeFromTop (8);
        listArea = r;
        view.setBounds (r);
        layoutRows();
    }

    void SoundcheckPage::paint (juce::Graphics& g)
    {
        g.fillAll (background);

        // intro
        auto t = introArea;
        g.setColour (text);
        g.setFont (fonts::ui (19.0f, true));
        g.drawText ("Soundcheck", t.removeFromTop (30), juce::Justification::bottomLeft);
        g.setColour (label);
        g.setFont (fonts::ui (13.0f));
        g.drawText (check.isRunning() ? juce::String::fromUTF8 ("Checking ") + check.devices[(size_t) juce::jmax (0, check.currentDevice())].name + juce::String::fromUTF8 ("… listen to your rig.")
                                      : juce::String ("Before the show: is every device there, does it answer, does it make sound, do channels and clock add up?"),
                    t, juce::Justification::centredLeft, true);

        if (check.devices.empty())
        {
            g.setColour (label);
            g.setFont (fonts::ui (14.0f));
            g.drawText ("No MIDI outputs found. Connect your synths or MIDI interface.", listArea, juce::Justification::centred);
        }

        // show checklist
        drawPanel (g, sideArea.toFloat());
        auto s = sideArea.reduced (16);
        drawLabel (g, "Show checklist", s.removeFromTop (16));
        s.removeFromTop (10);

        const auto items = check.showChecklist();
        int problems = 0;
        for (const auto& d : check.devices) if ((int) d.overall() >= (int) Level::warn) ++problems;
        for (const auto& i : items) if ((int) i.level >= (int) Level::warn) ++problems;

        // verdict
        auto v = s.removeFromTop (74).toFloat();
        const bool ready = problems == 0 && check.hasRun() && ! check.isRunning();
        const auto vc = check.isRunning() ? warn : (ready ? good : (problems > 0 ? warn : textMuted));
        g.setColour (vc.withAlpha (0.10f));
        g.fillRoundedRectangle (v, 6.0f);
        g.setColour (vc.withAlpha (0.55f));
        g.drawRoundedRectangle (v.reduced (0.5f), 6.0f, 1.2f);
        g.setColour (vc);
        g.setFont (fonts::ui (18.0f, true).withExtraKerningFactor (0.08f));
        const juce::String verdict = check.isRunning() ? juce::String ("CHECKING") : ready ? juce::String ("READY FOR THE SHOW")
                                   : problems > 0 ? juce::String (problems) + (problems == 1 ? " THING TO LOOK AT" : " THINGS TO LOOK AT")
                                                  : juce::String ("NOT CHECKED YET");
        g.drawText (verdict, v.toNearestInt().withTrimmedTop (12).withHeight (26), juce::Justification::centred);
        g.setColour (textMuted);
        g.setFont (fonts::ui (12.0f));
        g.drawText (check.hasRun() ? juce::String ("Run it again after replugging anything") : juce::String ("Press Run soundcheck"),
                    v.toNearestInt().withTrimmedTop (42).withHeight (18), juce::Justification::centred);
        s.removeFromTop (14);

        for (const auto& it : items)
        {
            auto row = s.removeFromTop (46);
            if (row.getBottom() > sideArea.getBottom() - 10) break;
            drawLed (g, { (float) row.getX() + 5.0f, (float) row.getY() + 10.0f }, 8.0f, levelColour (it.level), it.level != Level::unknown);
            g.setColour (text);
            g.setFont (fonts::ui (13.5f, true));
            g.drawText (it.title, row.withTrimmedLeft (20).withHeight (20), juce::Justification::centredLeft, true);
            g.setColour (it.level == Level::warn ? warn : it.level == Level::bad ? dangerSoft : textMuted);
            g.setFont (fonts::ui (12.0f));
            g.drawText (it.detail, row.withTrimmedLeft (20).withTrimmedTop (20).withHeight (18), juce::Justification::centredLeft, true);
        }
    }
}
