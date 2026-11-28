#include "MonitorPage.h"

namespace swtd::br41nrod
{
    using namespace swtd::colours;

    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }
    enum Columns { colTime = 1, colPort, colCh, colType, colData, colMeaning };

    MonitorPage::MonitorPage (AppCore& c) : core (c)
    {
        auto& settings = core.settings;
        wallClockOffsetMs = (double) juce::Time::currentTimeMillis() - nowMs();

        auto hidden = juce::StringArray::fromTokens (settings.getValue ("hiddenCategories", "Clock;Active Sensing"), ";", "");
        for (int i = 0; i < (int) Category::count; ++i)
            showCategory[(size_t) i] = ! hidden.contains (categoryName ((Category) i));
        hexView = settings.getBoolValue ("hexView", false);

        portList.onToggle = [this] (int index, bool enable) { core.engine.setPortEnabled (index, enable); saveSettings(); };
        addAndMakeVisible (portList);

        auto& h = table.getHeader();
        const auto colFlags = juce::TableHeaderComponent::notSortable;
        h.addColumn ("Time", colTime, 104, 90, 140, colFlags);
        h.addColumn ("Port", colPort, 150, 80, 300, colFlags);
        h.addColumn ("Ch", colCh, 40, 34, 60, colFlags);
        h.addColumn ("Type", colType, 120, 80, 200, colFlags);
        h.addColumn ("Data", colData, 170, 80, 500, colFlags);
        h.addColumn ("Meaning", colMeaning, 240, 80, 800, colFlags);
        h.setStretchToFitActive (true);
        table.setHeaderHeight (30);
        table.setRowHeight (24);
        table.setColour (juce::ListBox::backgroundColourId, panel);
        table.setOutlineThickness (0);
        addAndMakeVisible (table);

        for (int i = 0; i < (int) Category::count; ++i)
        {
            if ((Category) i == Category::other) continue;
            auto* b = filterButtons.add (new juce::TextButton ((Category) i == Category::activeSensing ? juce::String ("Sensing")
                                                                                                         : juce::String (categoryName ((Category) i))));
            b->setClickingTogglesState (true);
            b->setToggleState (showCategory[(size_t) i], juce::dontSendNotification);
            b->onClick = [this, b, i] { showCategory[(size_t) i] = b->getToggleState(); rebuildView(); saveSettings(); };
            b->setTooltip ("Show or hide " + juce::String (categoryName ((Category) i)) + " messages");
            addAndMakeVisible (b);
        }

        pauseButton.setClickingTogglesState (true);
        pauseButton.setTooltip ("Freeze the log view. Messages are still recorded.");
        pauseButton.onClick = [this] { setPaused (pauseButton.getToggleState()); };
        clearButton.onClick = [this]
        {
            core.log.clear(); rows.clear(); table.updateContent();
            inspector.show (nullptr, nullptr, {}, {}); repaint();
        };
        stuckButton.getProperties().set ("edge", juce::Colour (0xff4a3a1a).toString());
        stuckButton.setColour (juce::TextButton::buttonColourId, warnWell);
        stuckButton.setColour (juce::TextButton::textColourOffId, warn);
        stuckButton.onClick = [this] { showStuckNotesMenu(); };
        addAndMakeVisible (pauseButton);
        addAndMakeVisible (clearButton);
        addChildComponent (stuckButton);

        inspector.copyButton.onClick = [this]
        {
            const int sel = table.getSelectedRow();
            if (juce::isPositiveAndBelow (sel, (int) rows.size()))
            {
                const auto& e = rows[(size_t) sel].event;
                juce::SystemClipboard::copyTextToClipboard (toHex (e.bytes.data(), e.storedSize(), MidiEvent::maxInlineBytes));
            }
        };
        inspector.resendButton.onClick = [this] { showResendMenu(); };
        addAndMakeVisible (inspector);

        rebuildView();
        startTimerHz (30);
    }

    MonitorPage::~MonitorPage() { saveSettings(); }

    void MonitorPage::saveSettings()
    {
        juce::StringArray hidden;
        for (int i = 0; i < (int) Category::count; ++i)
            if (! showCategory[(size_t) i]) hidden.add (categoryName ((Category) i));
        auto& s = core.settings;
        s.setValue ("hiddenCategories", hidden.joinIntoString (";"));
        s.setValue ("hexView", hexView);
        s.setValue ("middleCOctave", core.describeOptions.middleCOctave);
        s.setValue ("disabledPorts", core.engine.getDisabledPortNames().joinIntoString ("\n"));
    }

    juce::String MonitorPage::formatTime (double ms) const
    {
        const auto wall = (juce::int64) (ms + wallClockOffsetMs);
        return juce::Time (wall).formatted ("%H:%M:%S") + "." + juce::String (wall % 1000).paddedLeft ('0', 3);
    }

    void MonitorPage::setPaused (bool p)
    {
        paused = p;
        pauseButton.setToggleState (p, juce::dontSendNotification);
        pauseButton.setButtonText (p ? "Resume" : "Pause");
        if (! p) rebuildView();
    }

    void MonitorPage::addEvent (const MidiEvent& e)
    {
        if (paused) return;
        auto d = describe (e.bytes.data(), e.storedSize(), core.describeOptions);
        if (! passesFilter (d)) return;
        rows.push_back ({ e, std::move (d) });
        pendingUpdate = true;
    }

    void MonitorPage::addEvents (const std::vector<MidiEvent>& events)
    {
        auto& sb = table.getVerticalScrollBar();
        wasFollowing = wasFollowing || sb.getCurrentRangeStart() + sb.getCurrentRangeSize() >= sb.getMaximumRangeLimit() - 1.0;
        for (const auto& e : events) addEvent (e);
    }

    void MonitorPage::addSentEvent (const MidiEvent& e)
    {
        core.log.add (e);
        addEvent (e);
    }

    void MonitorPage::rebuildView()
    {
        rows.clear();
        rows.reserve (core.log.size());
        for (size_t i = 0; i < core.log.size(); ++i)
        {
            const auto& e = core.log.at (i);
            auto d = describe (e.bytes.data(), e.storedSize(), core.describeOptions);
            if (passesFilter (d)) rows.push_back ({ e, std::move (d) });
        }
        table.deselectAllRows();
        table.updateContent();
        if (! rows.empty()) table.scrollToEnsureRowIsOnscreen ((int) rows.size() - 1);
        inspector.show (nullptr, nullptr, {}, {});
        repaint();
    }

    void MonitorPage::timerCallback()
    {
        if (! isShowing()) return;
        const double now = nowMs();

        if (rows.size() > maxRows)
        {
            rows.erase (rows.begin(), rows.begin() + (std::ptrdiff_t) (rows.size() - maxRows));
            table.deselectAllRows();
        }
        if (pendingUpdate)
        {
            auto& sb = table.getVerticalScrollBar();
            const bool following = wasFollowing || sb.getCurrentRangeStart() + sb.getCurrentRangeSize() >= sb.getMaximumRangeLimit() - 1.0;
            table.updateContent();
            if (following && ! rows.empty()) table.scrollToEnsureRowIsOnscreen ((int) rows.size() - 1);
            pendingUpdate = false;
            wasFollowing = false;
        }

        portList.setPorts (core.ports, now);

        const int stuck = core.heldNoteWarnings();
        if (stuck != stuckCount)
        {
            stuckCount = stuck;
            stuckButton.setButtonText (juce::String (stuck) + (stuck == 1 ? " held note" : " held notes"));
            stuckButton.setVisible (stuck > 0);
            resized();
        }

        clockText = "No clock received";
        const ClockAnalyzer* best = nullptr; uint16_t bestPort = 0;
        for (auto& [port, c] : core.clocks)
        {
            if (! c.isReceiving (now) || c.bpm() <= 0) continue;
            if (best == nullptr || (c.isRunning() && ! best->isRunning())
                || (c.isRunning() == best->isRunning() && c.bpm() > best->bpm()))
            { best = &c; bestPort = port; }
        }
        if (best != nullptr)
            clockText = "Clock in " + core.portName (bestPort) + ": " + juce::String (best->bpm(), 1) + juce::String::fromUTF8 (" BPM · jitter ±")
                      + juce::String (best->jitterMs(), 2) + juce::String::fromUTF8 (" ms · ") + juce::String (best->dropouts()) + " dropouts"
                      + (best->isRunning() ? juce::String::fromUTF8 (" · running") : juce::String::fromUTF8 (" · stopped"));

        statusText = juce::String ((int) rows.size()) + juce::String::fromUTF8 (" shown · ") + juce::String ((juce::int64) core.log.totalAdded())
                   + juce::String::fromUTF8 (" received · ") + juce::String ((juce::int64) core.engine.droppedEvents()) + " dropped";
        repaint (statusArea);
    }

    void MonitorPage::showSettingsMenu (juce::Component& target)
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Note names");
        m.addItem ("Middle C = C3 (Yamaha, Ableton, Cubase)", true, core.describeOptions.middleCOctave == 3,
                   [this] { core.describeOptions.middleCOctave = 3; rebuildView(); saveSettings(); core.sendChangeMessage(); });
        m.addItem ("Middle C = C4 (Roland, Logic, scientific)", true, core.describeOptions.middleCOctave == 4,
                   [this] { core.describeOptions.middleCOctave = 4; rebuildView(); saveSettings(); core.sendChangeMessage(); });
        m.addSeparator();
        m.addItem ("Show raw hex in the monitor", true, hexView, [this] { hexView = ! hexView; table.repaint(); saveSettings(); });
        m.addItem ("Rescan MIDI ports", [this] { core.engine.refreshPorts(); core.ports = core.engine.getPorts(); core.sendChangeMessage(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
    }

    void MonitorPage::showStuckNotesMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Note On without Note Off (held > 4 s)");
        for (const auto& n : core.stuckNotes.heldLongerThan (nowMs(), 4000.0))
            m.addItem (juce::String (noteName (n.note, core.describeOptions.middleCOctave)) + "  ch " + juce::String (n.channel)
                       + juce::String::fromUTF8 ("  ·  ") + core.portName (n.port) + juce::String::fromUTF8 ("  ·  ")
                       + juce::String ((nowMs() - n.sinceMs) / 1000.0, 0) + " s", false, false, nullptr);
        m.addSeparator();
        m.addItem ("Forget these notes (I released them)", [this] { core.stuckNotes.clearAll(); });
        m.addItem ("Panic: silence all outputs", [this] { core.panic(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&stuckButton));
    }

    void MonitorPage::showResendMenu()
    {
        const int sel = table.getSelectedRow();
        if (! juce::isPositiveAndBelow (sel, (int) rows.size())) return;
        const auto e = rows[(size_t) sel].event;

        juce::PopupMenu m;
        m.addSectionHeader ("Send this message to");
        bool any = false;
        for (const auto& p : core.ports)
            if (! p.isInput && p.open && ! e.truncated)
            {
                any = true;
                m.addItem (p.name, [this, e, idx = p.index] { core.engine.sendTo (idx, juce::MidiMessage (e.bytes.data(), e.storedSize())); });
            }
        if (e.truncated) m.addItem ("SysEx too long to resend in this version", false, false, nullptr);
        else if (! any) m.addItem ("No output open", false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inspector.resendButton));
    }

    // ---- table ---------------------------------------------------------------------------

    int MonitorPage::getNumRows() { return (int) rows.size(); }

    void MonitorPage::paintRowBackground (juce::Graphics& g, int row, int w, int h, bool selected)
    {
        if (selected) g.fillAll (goodWell);
        else if (juce::isPositiveAndBelow (row, (int) rows.size()) && rows[(size_t) row].event.direction == Direction::out)
            g.fillAll (juce::Colour (0xff121a16));
        g.setColour (juce::Colour (0xff1b1e21));
        g.fillRect (0, h - 1, w, 1);
    }

    void MonitorPage::paintCell (juce::Graphics& g, int row, int col, int w, int h, bool)
    {
        if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
        const auto& r = rows[(size_t) row];
        auto area = juce::Rectangle<int> (10, 0, w - 14, h);
        g.setFont (fonts::mono (12.0f));
        g.setColour (text);

        switch (col)
        {
            case colTime: g.setColour (label); g.drawText (formatTime (r.event.timeMs), area, juce::Justification::centredLeft); break;
            case colPort: g.drawText ((r.event.direction == Direction::out ? juce::String::fromUTF8 ("→ ") : juce::String())
                                      + core.portName (r.event.port), area, juce::Justification::centredLeft, true); break;
            case colCh:   g.drawText (r.desc.channel > 0 ? juce::String (r.desc.channel) : juce::String::fromUTF8 ("–"), area, juce::Justification::centredLeft); break;
            case colType:
                g.setColour (colourFor (r.desc));
                g.fillRoundedRectangle ((float) area.getX(), (float) h * 0.5f - 3.0f, 6.0f, 6.0f, 1.0f);
                g.setColour (text);
                g.drawText (r.desc.typeName, area.withTrimmedLeft (12), juce::Justification::centredLeft, true);
                break;
            case colData:
                g.drawText (hexView ? juce::String (toHex (r.event.bytes.data(), r.event.storedSize(), 16)) : juce::String (r.desc.data),
                            area, juce::Justification::centredLeft, true);
                break;
            case colMeaning:
                g.setFont (fonts::ui (12.5f)); g.setColour (textMuted);
                g.drawText (r.desc.meaning, area, juce::Justification::centredLeft, true);
                break;
            default: break;
        }
    }

    void MonitorPage::selectedRowsChanged (int last)
    {
        if (juce::isPositiveAndBelow (last, (int) rows.size()))
        {
            const auto& r = rows[(size_t) last];
            inspector.show (&r.event, &r.desc, formatTime (r.event.timeMs), core.portName (r.event.port));
        }
        else inspector.show (nullptr, nullptr, {}, {});
    }

    // ---- layout --------------------------------------------------------------------------

    void MonitorPage::resized()
    {
        auto r = getLocalBounds();
        statusArea = r.removeFromBottom (40);
        portList.setBounds (r.removeFromLeft (240));
        inspector.setBounds (r.removeFromRight (300));

        filterArea = r.removeFromTop (48);
        auto f = filterArea.reduced (14, 10);
        clearButton.setBounds (f.removeFromRight (64));
        f.removeFromRight (6);
        pauseButton.setBounds (f.removeFromRight (74));
        f.removeFromRight (6);
        if (stuckButton.isVisible()) { stuckButton.setBounds (f.removeFromRight (110)); f.removeFromRight (10); }
        for (auto* b : filterButtons)
        {
            const int w = juce::jmax (44, b->getButtonText().length() * 7 + 16);
            if (f.getWidth() < w) { b->setBounds ({}); continue; }
            b->setBounds (f.removeFromLeft (w));
            f.removeFromLeft (5);
        }
        table.setBounds (r);
        ledArea = statusArea.reduced (16, 7).withWidth (16 * 24);
    }

    void MonitorPage::paint (juce::Graphics& g)
    {
        g.fillAll (background);
        const double now = nowMs();

        g.setColour (panel);
        g.fillRect (filterArea);
        g.setColour (border);
        g.fillRect (filterArea.getX(), filterArea.getBottom() - 1, filterArea.getWidth(), 1);

        g.setColour (chrome);
        g.fillRect (statusArea);
        g.setColour (border);
        g.fillRect (statusArea.getX(), statusArea.getY(), statusArea.getWidth(), 1);

        auto leds = ledArea;
        for (int ch = 0; ch < 16; ++ch)
        {
            auto cell = leds.removeFromLeft (22).toFloat();
            leds.removeFromLeft (2);
            const bool hot = now - core.channelActivity[(size_t) ch] < 200.0;
            g.setColour (hot ? goodWell : panel);
            g.fillRoundedRectangle (cell, 3.0f);
            g.setColour (hot ? good : border);
            g.drawRoundedRectangle (cell.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (hot ? goodSoft : textOff);
            g.setFont (fonts::mono (10.0f));
            g.drawText (juce::String (ch + 1), cell.toNearestInt(), juce::Justification::centred);
        }

        auto info = statusArea.reduced (16, 0).withTrimmedLeft (ledArea.getWidth() + 20);
        g.setFont (fonts::mono (11.5f));
        auto clockArea = info.removeFromLeft (info.getWidth() * 3 / 5);
        g.setColour (label);
        g.drawText (statusText, info, juce::Justification::centredRight, true);
        g.setColour (clockText.startsWith ("No") ? textOff : goodSoft);
        g.drawText (clockText, clockArea, juce::Justification::centredLeft, true);
    }
}
