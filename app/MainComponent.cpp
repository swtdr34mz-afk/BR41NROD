#include "MainComponent.h"

namespace swtd::mididoc
{
    using namespace swtd::colours;

    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    static juce::Colour colourFor (const Description& d)
    {
        const auto t = d.type;
        if (t == MsgType::noteOn)          return good;
        if (t == MsgType::noteOff)         return juce::Colour (0xff4e6b5c);
        if (t == MsgType::controlChange)   return blue;
        if (t == MsgType::pitchBend)       return violet;
        if (t == MsgType::programChange)   return warn;
        if (t == MsgType::sysEx)           return pink;
        if (t == MsgType::polyAftertouch || t == MsgType::channelPressure) return blue.withMultipliedSaturation (0.5f);
        return textOff;
    }

    enum Columns { colTime = 1, colPort, colCh, colType, colData, colMeaning };

    // =====================================================================================
    // PortList
    // =====================================================================================

    void PortList::paint (juce::Graphics& g)
    {
        g.fillAll (chrome);
        hits.clear();

        auto area = getLocalBounds().reduced (12, 14);
        auto section = [&] (const juce::String& title, bool inputs)
        {
            drawLabel (g, title, area.removeFromTop (18));
            area.removeFromTop (4);
            bool any = false;
            for (const auto& p : ports)
            {
                if (p.isInput != inputs) continue;
                any = true;
                auto row = area.removeFromTop (34);
                area.removeFromTop (2);

                const bool active = p.open && nowMs - p.lastActivityMs < 150.0;
                if (p.open)
                {
                    g.setColour (key.withAlpha (0.6f));
                    g.fillRoundedRectangle (row.toFloat(), 4.0f);
                }
                auto r = row.reduced (10, 0);
                auto ledColour = ! p.error.isEmpty() ? danger : good;
                drawLed (g, { (float) r.getX() + 4.0f, (float) r.getCentreY() }, 7.0f,
                         ledColour, active || ! p.error.isEmpty());
                if (! p.open && p.error.isEmpty())
                {
                    g.setColour (borderHi);
                    g.drawEllipse (juce::Rectangle<float> (7, 7).withCentre ({ (float) r.getX() + 4.0f, (float) r.getCentreY() }), 1.0f);
                }
                r.removeFromLeft (18);

                juce::String state = ! p.online ? "offline" : (! p.enabled ? "off" : (p.error.isNotEmpty() ? "error" : ""));
                g.setFont (fonts::mono (11.0f));
                g.setColour (label);
                if (state.isNotEmpty())
                    g.drawText (state, r.removeFromRight (48), juce::Justification::centredRight);

                g.setFont (fonts::ui (13.0f, p.open));
                g.setColour (p.open ? text : textOff);
                g.drawText (p.name, r, juce::Justification::centredLeft, true);

                juce::String tip = p.name + (p.isInput ? " (input)" : " (output)");
                if (p.error.isNotEmpty()) tip << "\n" << p.error;
                else if (! p.online) tip << juce::String::fromUTF8 ("\nNot connected – reconnects automatically");
                tip << "\nClick to switch " << (p.enabled ? "off" : "on");
                if (p.online) hits.push_back ({ row, p.index, p.enabled, tip });
            }
            if (! any)
            {
                g.setFont (fonts::ui (12.0f));
                g.setColour (textOff);
                g.drawText (inputs ? "No inputs found" : "No outputs found", area.removeFromTop (28), juce::Justification::centredLeft);
            }
            area.removeFromTop (18);
        };

        section ("Inputs", true);
        section ("Outputs", false);

        auto hint = getLocalBounds().reduced (12).removeFromBottom (54);
        g.setColour (borderHi);
        g.drawRoundedRectangle (hint.toFloat(), 4.0f, 1.0f);
        g.setColour (label);
        g.setFont (fonts::ui (11.5f));
        g.drawFittedText (juce::String::fromUTF8 ("Plug devices in or out at any time – ports appear and reconnect on their own."),
                          hint.reduced (10, 6), juce::Justification::centredLeft, 3);

        g.setColour (border);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }

    void PortList::mouseUp (const juce::MouseEvent& e)
    {
        for (const auto& h : hits)
            if (h.area.contains (e.getPosition()) && onToggle)
            {
                onToggle (h.index, ! h.enabled);
                return;
            }
    }

    void PortList::mouseMove (const juce::MouseEvent& e)
    {
        for (const auto& h : hits)
            if (h.area.contains (e.getPosition())) { setTooltip (h.tip); setMouseCursor (juce::MouseCursor::PointingHandCursor); return; }
        setTooltip ({});
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    // =====================================================================================
    // Inspector
    // =====================================================================================

    Inspector::Inspector()
    {
        addAndMakeVisible (copyButton);
        addAndMakeVisible (resendButton);
        copyButton.setEnabled (false);
        resendButton.setEnabled (false);
    }

    void Inspector::show (const MidiEvent* e, const Description* d, const juce::String& t, const juce::String& port)
    {
        hasEvent = e != nullptr;
        if (hasEvent)
        {
            event = *e; desc = *d; timeText = t; portName = port;
            sysexProblem = desc.type == MsgType::sysEx
                ? juce::String (checkSysEx (event.bytes.data(), event.storedSize(), event.truncated))
                : juce::String();
        }
        copyButton.setEnabled (hasEvent);
        resendButton.setEnabled (hasEvent);
        repaint();
    }

    void Inspector::resized()
    {
        auto r = getLocalBounds().reduced (18).removeFromBottom (34);
        copyButton.setBounds (r.removeFromLeft ((r.getWidth() - 8) / 2));
        r.removeFromLeft (8);
        resendButton.setBounds (r);
    }

    void Inspector::paint (juce::Graphics& g)
    {
        g.fillAll (chrome);
        g.setColour (border);
        g.fillRect (0, 0, 1, getHeight());

        auto r = getLocalBounds().reduced (18);
        drawLabel (g, "Selected message", r.removeFromTop (16));

        if (! hasEvent)
        {
            g.setColour (textOff);
            g.setFont (fonts::ui (13.0f));
            g.drawFittedText ("Click a message in the log to see it in detail.", r.removeFromTop (60),
                              juce::Justification::topLeft, 3);
            return;
        }

        r.removeFromTop (6);
        g.setColour (text);
        g.setFont (fonts::ui (21.0f, true));
        g.drawText (juce::String (desc.typeName) + (event.direction == Direction::out ? "  (sent)" : ""),
                    r.removeFromTop (28), juce::Justification::centredLeft);
        g.setColour (label);
        g.setFont (fonts::mono (12.0f));
        g.drawText (timeText + juce::String::fromUTF8 (" · ") + portName, r.removeFromTop (18), juce::Justification::centredLeft, true);
        r.removeFromTop (14);

        // 2 x 2 value grid
        auto grid = r.removeFromTop (104);
        g.setColour (border);
        g.fillRoundedRectangle (grid.toFloat(), 4.0f);
        auto cell = [&] (juce::Rectangle<int> c, const juce::String& name, const juce::String& value)
        {
            g.setColour (well);
            g.fillRect (c);
            auto in = c.reduced (10, 8);
            drawLabel (g, name, in.removeFromTop (14));
            g.setColour (text);
            g.setFont (fonts::mono (14.0f));
            g.drawText (value, in, juce::Justification::centredLeft, true);
        };
        auto top = grid.reduced (1).removeFromTop (51);
        auto bottom = grid.reduced (1).removeFromBottom (51);
        const int half = top.getWidth() / 2;
        cell (top.removeFromLeft (half - 1), "Channel", desc.channel > 0 ? juce::String (desc.channel) : juce::String (juce::String::fromUTF8 ("—")));
        top.removeFromLeft (1);
        cell (top, "Size", juce::String ((int) event.size) + (event.size == 1 ? " byte" : " bytes"));
        cell (bottom.removeFromLeft (half - 1), "Value", desc.data.empty() ? juce::String (juce::String::fromUTF8 ("—")) : juce::String (desc.data));
        bottom.removeFromLeft (1);
        cell (bottom, "Raw", juce::String (toHex (event.bytes.data(), juce::jmin (event.storedSize(), 3))) + (event.size > 3 ? juce::String::fromUTF8 (" …") : ""));
        r.removeFromTop (14);

        // Value bar for 7-bit values
        int value = -1;
        if (desc.type == MsgType::controlChange || desc.type == MsgType::noteOn || desc.type == MsgType::polyAftertouch) value = event.bytes[2];
        else if (desc.type == MsgType::channelPressure || desc.type == MsgType::programChange) value = event.bytes[1];
        if (value >= 0 && event.size >= 2)
        {
            auto bar = r.removeFromTop (6).toFloat();
            g.setColour (key);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (good);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) value / 127.0f), 3.0f);
            auto scale = r.removeFromTop (16);
            g.setColour (label);
            g.setFont (fonts::mono (10.0f));
            g.drawText ("0", scale, juce::Justification::centredLeft);
            g.drawText (juce::String (value), scale, juce::Justification::centred);
            g.drawText ("127", scale, juce::Justification::centredRight);
            r.removeFromTop (10);
        }

        juce::String explain = desc.meaning;
        if (desc.type == MsgType::controlChange && event.bytes[1] == 74)
            explain = juce::String::fromUTF8 ("CC 74 is \"Brightness\" – most synths map it to filter cutoff. In MPE it carries per-note timbre.");
        if (explain.isNotEmpty())
        {
            g.setColour (textMuted);
            g.setFont (fonts::ui (13.0f));
            g.drawFittedText (explain, r.removeFromTop (56), juce::Justification::topLeft, 4);
        }

        if (desc.type == MsgType::sysEx)
        {
            r.removeFromTop (8);
            drawLabel (g, "SysEx check", r.removeFromTop (16));
            g.setFont (fonts::ui (13.0f));
            g.setColour (sysexProblem.isEmpty() ? goodSoft : warn);
            g.drawText (sysexProblem.isEmpty() ? juce::String ("Structure looks valid") : sysexProblem,
                        r.removeFromTop (20), juce::Justification::centredLeft);
            r.removeFromTop (8);
            drawLabel (g, "Bytes", r.removeFromTop (16));
            g.setColour (text);
            g.setFont (fonts::mono (11.5f));
            g.drawFittedText (juce::String (toHex (event.bytes.data(), event.storedSize(), 64)) + (event.truncated ? juce::String::fromUTF8 (" … (truncated)") : ""),
                              r.removeFromTop (100), juce::Justification::topLeft, 7);
        }
    }

    // =====================================================================================
    // MainComponent
    // =====================================================================================

    MainComponent::MainComponent (juce::PropertiesFile& s) : settings (s)
    {
        setLookAndFeel (&lnf);
        setWantsKeyboardFocus (true);
        wallClockOffsetMs = (double) juce::Time::currentTimeMillis() - nowMs();

        // Restore settings
        showCategory.fill (true);
        showCategory[(size_t) Category::clock] = false;
        showCategory[(size_t) Category::activeSensing] = false;
        auto hidden = juce::StringArray::fromTokens (settings.getValue ("hiddenCategories", "Clock;Active Sensing"), ";", "");
        for (int c = 0; c < (int) Category::count; ++c)
            showCategory[(size_t) c] = ! hidden.contains (categoryName ((Category) c));
        hexView = settings.getBoolValue ("hexView", false);
        describeOptions.middleCOctave = settings.getIntValue ("middleCOctave", 3);
        engine.setDisabledPortNames (juce::StringArray::fromTokens (settings.getValue ("disabledPorts"), "\n", ""));

        engine.onPortsChanged = [this] { portCache = engine.getPorts(); repaint(); };
        engine.onSent = [this] (const MidiEvent& e) { addEvent (e); };
        engine.refreshPorts();
        portCache = engine.getPorts();

        // Ports
        portList.onToggle = [this] (int index, bool enable)
        {
            engine.setPortEnabled (index, enable);
            saveSettings();
        };
        addAndMakeVisible (portList);

        // Monitor table
        auto& h = table.getHeader();
        h.addColumn ("Time", colTime, 104, 90, 140, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Port", colPort, 150, 80, 300, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Ch", colCh, 40, 34, 60, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Type", colType, 120, 80, 200, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Data", colData, 170, 80, 500, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Meaning", colMeaning, 240, 80, 800, juce::TableHeaderComponent::notSortable);
        h.setStretchToFitActive (true);
        table.setHeaderHeight (30);
        table.setRowHeight (24);
        table.setColour (juce::ListBox::backgroundColourId, panel);
        table.setOutlineThickness (0);
        table.setMultipleSelectionEnabled (false);
        addAndMakeVisible (table);

        // Filters
        for (int c = 0; c < (int) Category::count; ++c)
        {
            if ((Category) c == Category::other) continue;
            auto* b = filterButtons.add (new juce::TextButton (categoryName ((Category) c)));
            b->setClickingTogglesState (true);
            b->setToggleState (showCategory[(size_t) c], juce::dontSendNotification);
            b->onClick = [this, b, c]
            {
                showCategory[(size_t) c] = b->getToggleState();
                rebuildView();
                saveSettings();
            };
            b->setTooltip ("Show or hide " + juce::String (categoryName ((Category) c)) + " messages");
            addAndMakeVisible (b);
        }

        // Header buttons
        pauseButton.setClickingTogglesState (true);
        pauseButton.setTooltip ("Freeze the log view (Space). Messages are still recorded.");
        pauseButton.onClick = [this]
        {
            paused = pauseButton.getToggleState();
            pauseButton.setButtonText (paused ? "Resume" : "Pause");
            if (! paused) rebuildView();
        };
        clearButton.setTooltip ("Clear the log (Ctrl/Cmd + K)");
        clearButton.onClick = [this] { log.clear(); rows.clear(); table.updateContent(); inspector.show (nullptr, nullptr, {}, {}); repaint(); };
        panicButton.getProperties().set ("caps", true);
        panicButton.getProperties().set ("edge", danger.toString());
        panicButton.setColour (juce::TextButton::buttonColourId, dangerWell);
        panicButton.setColour (juce::TextButton::textColourOffId, dangerSoft);
        panicButton.setTooltip ("All notes off, all sound off and sustain off on every output and channel (Ctrl/Cmd + Shift + P)");
        panicButton.onClick = [this] { doPanic(); };
        settingsButton.onClick = [this] { showSettingsMenu(); };
        stuckButton.getProperties().set ("edge", juce::Colour (0xff4a3a1a).toString());
        stuckButton.setColour (juce::TextButton::buttonColourId, warnWell);
        stuckButton.setColour (juce::TextButton::textColourOffId, warn);
        stuckButton.onClick = [this] { showStuckNotesMenu(); };
        stuckButton.setVisible (false);
        for (auto* b : { &pauseButton, &clearButton, &settingsButton, &panicButton })
            addAndMakeVisible (b);
        addChildComponent (stuckButton);

        // Inspector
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

        setSize (1280, 820);
        startTimerHz (30);
    }

    MainComponent::~MainComponent()
    {
        stopTimer();
        saveSettings();
        setLookAndFeel (nullptr);
    }

    void MainComponent::saveSettings()
    {
        juce::StringArray hidden;
        for (int c = 0; c < (int) Category::count; ++c)
            if (! showCategory[(size_t) c]) hidden.add (categoryName ((Category) c));
        settings.setValue ("hiddenCategories", hidden.joinIntoString (";"));
        settings.setValue ("hexView", hexView);
        settings.setValue ("middleCOctave", describeOptions.middleCOctave);
        settings.setValue ("disabledPorts", engine.getDisabledPortNames().joinIntoString ("\n"));
        settings.saveIfNeeded();
    }

    // ---------------------------------------------------------------------------------------

    juce::String MainComponent::formatTime (double ms) const
    {
        const auto wall = (juce::int64) (ms + wallClockOffsetMs);
        return juce::Time (wall).formatted ("%H:%M:%S") + "." + juce::String (wall % 1000).paddedLeft ('0', 3);
    }

    juce::String MainComponent::portName (int index) const
    {
        for (const auto& p : portCache)
            if (p.index == index) return p.name;
        return "Port " + juce::String (index);
    }

    bool MainComponent::passesFilter (const Description& d) const
    {
        return showCategory[(size_t) d.category];
    }

    void MainComponent::addEvent (const MidiEvent& e)
    {
        log.add (e);

        if (e.direction == Direction::in)
        {
            stuckNotes.process (e);
            const auto st = e.status();
            if (st == 0xF8 || st == 0xFA || st == 0xFB || st == 0xFC)
                clocks[e.port].process (e);
            if (e.isChannelMessage())
                channelActivity[(size_t) e.channel() - 1] = e.timeMs;
        }

        if (paused) return;
        auto d = describe (e.bytes.data(), e.storedSize(), describeOptions);
        if (! passesFilter (d)) return;
        rows.push_back ({ e, std::move (d) });
    }

    void MainComponent::rebuildView()
    {
        rows.clear();
        rows.reserve (log.size());
        for (size_t i = 0; i < log.size(); ++i)
        {
            const auto& e = log.at (i);
            auto d = describe (e.bytes.data(), e.storedSize(), describeOptions);
            if (passesFilter (d)) rows.push_back ({ e, std::move (d) });
        }
        table.deselectAllRows();
        table.updateContent();
        if (! rows.empty()) table.scrollToEnsureRowIsOnscreen ((int) rows.size() - 1);
        inspector.show (nullptr, nullptr, {}, {});
        repaint();
    }

   #if MIDIDOC_SELFTEST
    static void selfTestFeed (std::vector<MidiEvent>& out, double now)
    {
        static double next = 0; static int step = 0;
        if (next <= 0.0) next = now;
        while (next < now)
        {
            const int i = step++;
            std::vector<uint8_t> b;
            switch (i % 9)
            {
                case 0: b = { 0x91, (uint8_t) (60 + (i / 9) % 5), 100 }; break;
                case 1: b = { 0xB1, 74, (uint8_t) ((i * 7) % 128) }; break;
                case 2: b = { 0x81, (uint8_t) (60 + (i / 9) % 5), 0 }; break;
                case 3: b = { 0x99, 36, 127 }; break;
                case 4: b = { 0x89, 36, 0 }; break;
                case 5: b = { 0xE1, 0x00, 0x48 }; break;
                case 6: b = { 0xC0, 12 }; break;
                case 7: b = { 0xF0, 0x7E, 0x00, 0x06, 0x02, 0x47, 0x01, 0x02, 0x03, 0x04, 0, 0, 0, 0, 0xF7 }; break;
                default: b = { 0xF8 }; break;
            }
            out.push_back (MidiEvent::make (next, (uint16_t) (i % 9 >= 3 && i % 9 <= 4 ? 1 : 0), b.data(), (uint32_t) b.size()));
            if (i == 4) { uint8_t held[] = { 0x91, 67, 88 }; out.push_back (MidiEvent::make (next, 0, held, 3)); }
            next += 60.0;
        }
        static double nextClock = 0;
        if (nextClock <= 0.0) nextClock = now;
        for (; nextClock < now; nextClock += 60000.0 / (122.0 * 24.0))
        {
            uint8_t c[] = { 0xF8 };
            out.push_back (MidiEvent::make (nextClock, 1, c, 1));
        }
    }
   #endif

    void MainComponent::timerCallback()
    {
        const double now = nowMs();
        incoming.clear();
        engine.drain (incoming);
       #if MIDIDOC_SELFTEST
        selfTestFeed (incoming, now); // test builds only: synthetic traffic for UI checks without hardware
        if (log.totalAdded() > 150 && table.getSelectedRow() < 0 && ! paused)
            for (int i = (int) rows.size() - 1; i >= 0; --i)
                if (rows[(size_t) i].desc.type == (juce::SystemStats::getEnvironmentVariable ("MIDIDOC_SELECT", "cc") == "sysex" ? MsgType::sysEx : MsgType::controlChange))
                { table.selectRow (i); pauseButton.triggerClick(); break; }
       #endif

        auto& sb = table.getVerticalScrollBar();
        const bool following = sb.getCurrentRangeStart() + sb.getCurrentRangeSize() >= sb.getMaximumRangeLimit() - 1.0;
        const size_t before = rows.size();

        for (const auto& e : incoming) addEvent (e);

        if (rows.size() > maxRows)
        {
            const auto excess = rows.size() - maxRows;
            rows.erase (rows.begin(), rows.begin() + (std::ptrdiff_t) excess);
            table.deselectAllRows();
        }
        if (rows.size() != before || incoming.size() > 0)
        {
            table.updateContent();
            if (following && ! rows.empty()) table.scrollToEnsureRowIsOnscreen ((int) rows.size() - 1);
        }

        // Ports and LEDs
        portCache = engine.getPorts();
        portList.setPorts (portCache, now);

        // Stuck notes: held for more than 4 seconds
        const auto stuck = stuckNotes.heldLongerThan (now, 4000.0);
        if ((int) stuck.size() != stuckCount)
        {
            stuckCount = (int) stuck.size();
            stuckButton.setButtonText (juce::String (stuckCount) + (stuckCount == 1 ? " held note" : " held notes"));
            stuckButton.setVisible (stuckCount > 0);
            resized();
        }

        // Clock: show the most plausible clock source (running first, then the fastest steady one)
        clockText = "No clock received";
        const ClockAnalyzer* best = nullptr; uint16_t bestPort = 0;
        for (auto& [port, c] : clocks)
        {
            if (! c.isReceiving (now) || c.bpm() <= 0) continue;
            if (best == nullptr || (c.isRunning() && ! best->isRunning())
                || (c.isRunning() == best->isRunning() && c.bpm() > best->bpm()))
            { best = &c; bestPort = port; }
        }
        if (best != nullptr)
            clockText = "Clock " + portName (bestPort) + ": " + juce::String (best->bpm(), 1) + juce::String::fromUTF8 (" BPM · jitter ±")
                      + juce::String (best->jitterMs(), 2) + juce::String::fromUTF8 (" ms · ") + juce::String (best->dropouts()) + " dropouts"
                      + (best->isRunning() ? juce::String::fromUTF8 (" · running") : juce::String::fromUTF8 (" · stopped"));

        statusText = juce::String ((int) rows.size()) + juce::String::fromUTF8 (" shown · ") + juce::String ((juce::int64) log.totalAdded())
                   + juce::String::fromUTF8 (" received · ") + juce::String ((juce::int64) engine.droppedEvents()) + " dropped";

        repaint (headerArea);
        repaint (statusArea);
    }

    // ---------------------------------------------------------------------------------------

    void MainComponent::doPanic()
    {
        const int sent = engine.sendPanic();
        panicFlashUntil = nowMs() + 600.0;
        if (sent == 0)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Panic",
                                                    "No MIDI output is open, so there was nothing to send to.");
        repaint (headerArea);
    }

    void MainComponent::showSettingsMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Note names");
        m.addItem ("Middle C = C3 (Yamaha, Ableton, Cubase)", true, describeOptions.middleCOctave == 3, [this] { describeOptions.middleCOctave = 3; rebuildView(); saveSettings(); });
        m.addItem ("Middle C = C4 (Roland, Logic, scientific)", true, describeOptions.middleCOctave == 4, [this] { describeOptions.middleCOctave = 4; rebuildView(); saveSettings(); });
        m.addSeparator();
        m.addItem ("Show raw hex in Data column", true, hexView, [this] { hexView = ! hexView; table.repaint(); saveSettings(); });
        m.addSeparator();
        m.addItem ("Rescan MIDI ports", [this] { engine.refreshPorts(); portCache = engine.getPorts(); repaint(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settingsButton));
    }

    void MainComponent::showStuckNotesMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Note On without Note Off (held > 4 s)");
        for (const auto& n : stuckNotes.heldLongerThan (nowMs(), 4000.0))
            m.addItem (juce::String (noteName (n.note, describeOptions.middleCOctave)) + "  ch " + juce::String (n.channel)
                       + juce::String::fromUTF8 ("  ·  ") + portName (n.port) + juce::String::fromUTF8 ("  ·  ") + juce::String ((nowMs() - n.sinceMs) / 1000.0, 0) + " s",
                       false, false, nullptr);
        m.addSeparator();
        m.addItem ("Forget these notes (I released them)", [this] { stuckNotes.clearAll(); });
        m.addItem ("Panic: silence all outputs", [this] { doPanic(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&stuckButton));
    }

    void MainComponent::showResendMenu()
    {
        const int sel = table.getSelectedRow();
        if (! juce::isPositiveAndBelow (sel, (int) rows.size())) return;
        const auto e = rows[(size_t) sel].event;

        juce::PopupMenu m;
        m.addSectionHeader ("Send this message to");
        bool any = false;
        for (const auto& p : portCache)
            if (! p.isInput && p.open)
            {
                any = true;
                m.addItem (p.name, [this, e, idx = p.index]
                {
                    if (e.truncated) return; // never send a cut-off SysEx
                    engine.sendTo (idx, juce::MidiMessage (e.bytes.data(), e.storedSize()));
                });
            }
        if (! any) m.addItem ("No output open", false, false, nullptr);
        if (e.truncated) m.addItem ("(SysEx too long to resend in this version)", false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inspector.resendButton));
    }

    bool MainComponent::keyPressed (const juce::KeyPress& k)
    {
        if (k == juce::KeyPress::spaceKey) { pauseButton.triggerClick(); return true; }
        if (k == juce::KeyPress ('k', juce::ModifierKeys::commandModifier, 0)) { clearButton.triggerClick(); return true; }
        if (k == juce::KeyPress ('p', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) { doPanic(); return true; }
        return false;
    }

    // ---------------------------------------------------------------------------------------
    // Table model

    int MainComponent::getNumRows() { return (int) rows.size(); }

    void MainComponent::paintRowBackground (juce::Graphics& g, int row, int w, int h, bool selected)
    {
        if (selected) g.fillAll (goodWell);
        else if (juce::isPositiveAndBelow (row, (int) rows.size()) && rows[(size_t) row].event.direction == Direction::out)
            g.fillAll (juce::Colour (0xff121a16));
        g.setColour (juce::Colour (0xff1b1e21));
        g.fillRect (0, h - 1, w, 1);
    }

    void MainComponent::paintCell (juce::Graphics& g, int row, int col, int w, int h, bool)
    {
        if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
        const auto& r = rows[(size_t) row];
        auto area = juce::Rectangle<int> (10, 0, w - 14, h);
        g.setFont (fonts::mono (12.0f));

        switch (col)
        {
            case colTime:
                g.setColour (label);
                g.drawText (formatTime (r.event.timeMs), area, juce::Justification::centredLeft);
                break;
            case colPort:
                g.setColour (text);
                g.drawText ((r.event.direction == Direction::out ? juce::String::fromUTF8 ("→ ") : "") + portName (r.event.port), area,
                            juce::Justification::centredLeft, true);
                break;
            case colCh:
                g.setColour (text);
                g.drawText (r.desc.channel > 0 ? juce::String (r.desc.channel) : juce::String (juce::String::fromUTF8 ("–")), area, juce::Justification::centredLeft);
                break;
            case colType:
            {
                g.setColour (colourFor (r.desc));
                g.fillRoundedRectangle ((float) area.getX(), (float) h * 0.5f - 3.0f, 6.0f, 6.0f, 1.0f);
                g.setColour (text);
                g.drawText (r.desc.typeName, area.withTrimmedLeft (12), juce::Justification::centredLeft, true);
                break;
            }
            case colData:
                g.setColour (text);
                g.drawText (hexView ? juce::String (toHex (r.event.bytes.data(), r.event.storedSize(), 16)) : juce::String (r.desc.data),
                            area, juce::Justification::centredLeft, true);
                break;
            case colMeaning:
                g.setFont (fonts::ui (12.5f));
                g.setColour (textMuted);
                g.drawText (r.desc.meaning, area, juce::Justification::centredLeft, true);
                break;
            default: break;
        }
    }

    void MainComponent::selectedRowsChanged (int last)
    {
        if (juce::isPositiveAndBelow (last, (int) rows.size()))
        {
            const auto& r = rows[(size_t) last];
            inspector.show (&r.event, &r.desc, formatTime (r.event.timeMs), portName (r.event.port));
        }
        else inspector.show (nullptr, nullptr, {}, {});
    }

    // ---------------------------------------------------------------------------------------
    // Layout and painting

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (64);
        statusArea = r.removeFromBottom (40);

        auto hdr = headerArea.reduced (16, 14);
        panicButton.setBounds (hdr.removeFromRight (96));
        hdr.removeFromRight (8);
        settingsButton.setBounds (hdr.removeFromRight (84));
        hdr.removeFromRight (8);
        clearButton.setBounds (hdr.removeFromRight (70));
        hdr.removeFromRight (8);
        pauseButton.setBounds (hdr.removeFromRight (80));
        hdr.removeFromRight (16);
        if (stuckButton.isVisible()) stuckButton.setBounds (hdr.removeFromRight (120));

        portList.setBounds (r.removeFromLeft (240));
        inspector.setBounds (r.removeFromRight (300));

        filterArea = r.removeFromTop (48);
        auto f = filterArea.reduced (14, 10);
        for (auto* b : filterButtons)
        {
            const int w = juce::jmax (52, b->getButtonText().length() * 7 + 20);
            if (f.getWidth() < w) { b->setBounds ({}); continue; }
            b->setBounds (f.removeFromLeft (w));
            f.removeFromLeft (6);
        }
        table.setBounds (r);

        ledArea = statusArea.reduced (16, 7).withWidth (16 * 24);
    }

    void MainComponent::paint (juce::Graphics& g)
    {
        g.fillAll (background);
        const double now = nowMs();

        // Header -----------------------------------------------------------------------
        const auto header = headerArea;
        g.setColour (chrome);
        g.fillRect (header);
        g.setColour (border);
        g.fillRect (header.withTop (header.getBottom() - 1));

        auto brand = header.reduced (18, 0).removeFromLeft (230);
        auto logo = brand.removeFromLeft (30).withSizeKeepingCentre (30, 30).toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (logo, 5.0f);
        g.setColour (borderHi);
        g.drawRoundedRectangle (logo.reduced (0.5f), 5.0f, 1.0f);
        juce::Path pulse;
        const auto lx = logo.getX(), ly = logo.getY();
        pulse.startNewSubPath (lx + 6, ly + 16); pulse.lineTo (lx + 11, ly + 16); pulse.lineTo (lx + 13.2f, ly + 9.5f);
        pulse.lineTo (lx + 17.5f, ly + 21.5f); pulse.lineTo (lx + 19.7f, ly + 16); pulse.lineTo (lx + 24, ly + 16);
        g.setColour (good);
        g.strokePath (pulse, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        brand.removeFromLeft (12);
        drawLabel (g, "SWTD AUDIO", brand.removeFromTop (brand.getHeight() / 2).withTrimmedTop (8), juce::Justification::bottomLeft, swtd::colours::brand);
        g.setColour (text);
        g.setFont (fonts::ui (17.0f, true).withExtraKerningFactor (0.12f));
        g.drawText ("MIDI DOCTOR", brand.withTrimmedBottom (6), juce::Justification::topLeft);

        // Status chips
        int ins = 0, outs = 0;
        for (const auto& p : portCache) { if (p.open) { if (p.isInput) ++ins; else ++outs; } }
        auto chip = juce::Rectangle<int> (header.getX() + 270, header.getCentreY() - 15, 190, 30);
        g.setColour (inset);
        g.fillRoundedRectangle (chip.toFloat(), 4.0f);
        g.setColour (border);
        g.drawRoundedRectangle (chip.toFloat().reduced (0.5f), 4.0f, 1.0f);
        drawLed (g, { (float) chip.getX() + 14.0f, (float) chip.getCentreY() }, 7.0f, good, ins + outs > 0);
        g.setColour (text);
        g.setFont (fonts::mono (12.0f));
        g.drawText (juce::String (ins) + juce::String::fromUTF8 (" inputs · ") + juce::String (outs) + " outputs", chip.withTrimmedLeft (26),
                    juce::Justification::centredLeft);

        if (now < panicFlashUntil)
        {
            g.setColour (danger.withAlpha (0.15f));
            g.fillRect (getLocalBounds().removeFromTop (64));
        }

        // Filter bar --------------------------------------------------------------------
        g.setColour (panel);
        g.fillRect (filterArea);
        g.setColour (border);
        g.fillRect (filterArea.getX(), filterArea.getBottom() - 1, filterArea.getWidth(), 1);

        // Status bar --------------------------------------------------------------------
        g.setColour (chrome);
        g.fillRect (statusArea);
        g.setColour (border);
        g.fillRect (statusArea.getX(), statusArea.getY(), statusArea.getWidth(), 1);

        auto leds = ledArea;
        for (int ch = 0; ch < 16; ++ch)
        {
            auto cell = leds.removeFromLeft (22).toFloat();
            leds.removeFromLeft (2);
            const bool hot = now - channelActivity[(size_t) ch] < 200.0;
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
        g.setColour (label);
        auto clockArea = info.removeFromLeft (info.getWidth() * 3 / 5);
        g.drawText (statusText, info, juce::Justification::centredRight, true);
        g.setColour (clockText.startsWith ("No") ? textOff : goodSoft);
        g.drawText (clockText, clockArea, juce::Justification::centredLeft, true);
    }
}
