#include "ZonesPage.h"

namespace swtd::mididoc
{
    using namespace swtd::colours;

    juce::Colour zoneColour (int i)
    {
        static const juce::uint32 c[] = { 0xff7fb8ff, 0xff3be08a, 0xfff2b33d, 0xffc79bff, 0xffff8fb1, 0xff00d1e0 };
        return juce::Colour (c[(size_t) (i % 6)]);
    }

    static bool isBlack (int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }

    // =====================================================================================

    void KeyboardView::paint (juce::Graphics& g)
    {
        const auto& zones = core.session.song().zones;
        auto r = getLocalBounds();
        const int lanes = juce::jlimit (1, 6, (int) zones.size());
        auto laneArea = r.removeFromTop (lanes * 18);
        r.removeFromTop (6);

        int whiteCount = 0;
        for (int n = firstNote; n <= lastNote; ++n) if (! isBlack (n)) ++whiteCount;
        const float ww = (float) r.getWidth() / (float) whiteCount;

        auto xOf = [&] (int note) -> float   // left edge of a note's white-key position
        {
            int w = 0;
            for (int n = firstNote; n < note; ++n) if (! isBlack (n)) ++w;
            return (float) r.getX() + (float) w * ww - (isBlack (note) ? ww * 0.3f : 0.0f);
        };
        auto widthOf = [&] (int note) { return isBlack (note) ? ww * 0.6f : ww; };

        // zone lanes
        for (int i = 0; i < (int) zones.size() && i < 6; ++i)
        {
            const auto& z = zones[(size_t) i];
            const int lo = juce::jmax (firstNote, z.lowNote), hi = juce::jmin (lastNote, z.highNote);
            if (lo > hi) continue;
            auto lane = juce::Rectangle<float> (xOf (lo), (float) laneArea.getY() + (float) i * 18.0f,
                                                xOf (hi) + widthOf (hi) - xOf (lo), 15.0f);
            const auto col = zoneColour (i);
            g.setColour (col.withAlpha (0.16f));
            g.fillRoundedRectangle (lane, 3.0f);
            g.setColour (col.withAlpha (0.7f));
            g.drawRoundedRectangle (lane.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (col.brighter (0.4f));
            g.setFont (fonts::ui (11.0f, true));
            juce::String text = z.name + juce::String::fromUTF8 (" · ") + z.dstPort
                              + (z.dstChannel > 0 ? " ch " + juce::String (z.dstChannel) : juce::String())
                              + (z.transpose != 0 ? " " + juce::String (z.transpose > 0 ? "+" : "") + juce::String (z.transpose) + " st" : juce::String())
                              + (z.velMin > 1 ? " vel > " + juce::String (z.velMin - 1) : juce::String());
            g.drawText (text, lane.toNearestInt().reduced (6, 0), juce::Justification::centredLeft, true);
        }

        // keybed
        g.setColour (inset);
        g.fillRoundedRectangle (r.toFloat().expanded (4.0f), 5.0f);

        auto keyColour = [&] (int n, juce::Colour base)
        {
            if (core.keysDown[(size_t) n] <= 0) return base;
            for (int i = 0; i < (int) zones.size(); ++i)
                if (n >= zones[(size_t) i].lowNote && n <= zones[(size_t) i].highNote) return zoneColour (i);
            return good;
        };

        for (int n = firstNote; n <= lastNote; ++n)
        {
            if (isBlack (n)) continue;
            auto k = juce::Rectangle<float> (xOf (n) + 1.0f, (float) r.getY(), ww - 2.0f, (float) r.getHeight());
            g.setColour (keyColour (n, juce::Colour (0xffd9dcdf)));
            g.fillRoundedRectangle (k, 2.5f);
            g.setColour (juce::Colour (0xffa9aeb3));
            g.fillRect (k.removeFromBottom (5.0f));
            if (n % 12 == 0)
            {
                g.setColour (juce::Colour (0xff5e656d));
                g.setFont (fonts::mono (9.5f));
                g.drawText (noteText (n, core.describeOptions.middleCOctave),
                            juce::Rectangle<float> (xOf (n), (float) r.getBottom() - 22.0f, ww, 14.0f).toNearestInt(), juce::Justification::centred);
            }
        }
        for (int n = firstNote; n <= lastNote; ++n)
        {
            if (! isBlack (n)) continue;
            auto k = juce::Rectangle<float> (xOf (n), (float) r.getY(), ww * 0.6f, (float) r.getHeight() * 0.6f);
            g.setColour (keyColour (n, juce::Colour (0xff141618)));
            g.fillRoundedRectangle (k, 2.0f);
        }
    }

    // =====================================================================================

    namespace
    {
        struct PassDef { const char* label; uint32_t bit; const char* tip; };
        const PassDef passDefs[] = {
            { "Notes", Pass::notes, "Notes" }, { "CC", Pass::controllers, "Control change (knobs, wheels, pedals)" },
            { "Pitch", Pass::pitchBend, "Pitch bend" }, { "AT", Pass::aftertouch, "Aftertouch" },
            { "PC", Pass::program, "Program change" }, { "SysEx", Pass::sysEx, "System exclusive" },
            { "Clock", Pass::clock, "Incoming MIDI clock (off when the laptop is the master clock)" },
            { "Transport", Pass::transport, "Start / Stop / Continue / Song Position" } };

        void fillChannels (juce::ComboBox& b, const juce::String& first)
        {
            b.addItem (first, 1);
            for (int ch = 1; ch <= 16; ++ch) b.addItem ("Ch " + juce::String (ch), ch + 1);
        }

        void fillPorts (juce::ComboBox& b, const juce::StringArray& names, const juce::String& current, const juce::String& anyText)
        {
            int id = 1;
            if (anyText.isNotEmpty()) b.addItem (anyText, id++);
            auto all = names;
            if (current.isNotEmpty()) all.addIfNotAlreadyThere (current);
            for (const auto& n : all) b.addItem (n, id++);
            if (current.isEmpty()) b.setSelectedId (anyText.isNotEmpty() ? 1 : 0, juce::dontSendNotification);
            else b.setText (current, juce::dontSendNotification);
        }

        juce::String ccMapText (const std::vector<CcMap>& maps)
        {
            juce::StringArray a;
            for (auto& m : maps) a.add (juce::String (m.from) + ">" + juce::String (m.to));
            return a.joinIntoString (", ");
        }

        std::vector<CcMap> parseCcMaps (const juce::String& t)
        {
            std::vector<CcMap> out;
            for (auto tok : juce::StringArray::fromTokens (t, ", ;", ""))
            {
                tok = tok.trim();
                if (! tok.contains (">")) continue;
                const int a = tok.upToFirstOccurrenceOf (">", false, false).getIntValue();
                const int b = tok.fromFirstOccurrenceOf (">", false, false).getIntValue();
                if (a >= 0 && a <= 127 && b >= 0 && b <= 127 && out.size() < 8) out.push_back ({ (uint8_t) a, (uint8_t) b });
            }
            return out;
        }
    }

    ZoneRow::ZoneRow (AppCore& c, int i) : core (c), index (i)
    {
        auto& z = zone();
        const int middleC = core.describeOptions.middleCOctave;

        name.setText (z.name, false);
        name.onTextChange = [this] { zone().name = name.getText(); changed (false); };
        name.setColour (juce::TextEditor::backgroundColourId, inset);
        name.setColour (juce::TextEditor::outlineColourId, border);
        name.setFont (fonts::ui (14.0f, true));

        fillPorts (src, core.inputNames(), z.srcPort, "Any input");
        src.onChange = [this] { zone().srcPort = src.getSelectedId() == 1 ? juce::String() : src.getText(); changed(); };
        fillChannels (srcCh, "Any ch");
        srcCh.setSelectedId (z.srcChannel + 1, juce::dontSendNotification);
        srcCh.onChange = [this] { zone().srcChannel = srcCh.getSelectedId() - 1; changed(); };
        fillPorts (dst, core.outputNames(), z.dstPort, {});
        dst.setTextWhenNothingSelected ("Choose device");
        dst.onChange = [this] { zone().dstPort = dst.getText(); changed(); };
        fillChannels (dstCh, "Keep ch");
        dstCh.setSelectedId (z.dstChannel + 1, juce::dontSendNotification);
        dstCh.onChange = [this] { zone().dstChannel = dstCh.getSelectedId() - 1; changed(); };

        auto noteFmt = [middleC] (int v) { return noteText (v, middleC); };
        low.textFromValue = noteFmt; high.textFromValue = noteFmt;
        low.setValue (z.lowNote); high.setValue (z.highNote);
        low.onChange = [this] (int v) { zone().lowNote = v; if (high.getValue() < v) { high.setValue (v); zone().highNote = v; } changed(); };
        high.onChange = [this] (int v) { zone().highNote = v; if (low.getValue() > v) { low.setValue (v); zone().lowNote = v; } changed(); };
        transpose.textFromValue = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v); };
        transpose.setValue (z.transpose);
        transpose.onChange = [this] (int v) { zone().transpose = v; changed(); };
        velMin.setValue (z.velMin); velMax.setValue (z.velMax);
        velMin.setTooltip ("Only notes played at least this hard reach this zone (use for layers)");
        velMin.onChange = [this] (int v) { zone().velMin = v; if (velMax.getValue() < v) { velMax.setValue (v); zone().velMax = v; } changed(); };
        velMax.onChange = [this] (int v) { zone().velMax = v; if (velMin.getValue() > v) { velMin.setValue (v); zone().velMin = v; } changed(); };
        curve.textFromValue = [] (int v) { return v == 0 ? juce::String ("linear") : (v > 0 ? "+" : "") + juce::String (v); };
        curve.step = 5;
        curve.setValue (z.velCurve);
        curve.setTooltip ("Positive: soft playing comes out louder. Negative: you have to hit harder.");
        curve.onChange = [this] (int v) { zone().velCurve = v; changed(); };
        fixed.textFromValue = [] (int v) { return v == 0 ? juce::String ("off") : juce::String (v); };
        fixed.setValue (z.fixedVelocity);
        fixed.onChange = [this] (int v) { zone().fixedVelocity = v; changed(); };

        learn.setTooltip ("Press the lowest and then the highest key of this zone on your controller");
        learn.onClick = [this]
        {
            learn.setButtonText ("Press lowest key");
            core.beginLearn ([this] (int, bool isNote, int, int n1)
            {
                if (! isNote) { learn.setButtonText ("Learn range"); return; }
                learn.setButtonText ("Press highest key");
                core.beginLearn ([this, n1] (int, bool isNote2, int, int n2)
                {
                    learn.setButtonText ("Learn range");
                    if (! isNote2) return;
                    zone().lowNote = juce::jmin (n1, n2); zone().highNote = juce::jmax (n1, n2);
                    low.setValue (zone().lowNote); high.setValue (zone().highNote);
                    changed();
                });
            });
        };

        remove.setTooltip ("Delete this zone");
        remove.onClick = [this]
        {
            auto& zones = core.session.song().zones;
            if (juce::isPositiveAndBelow (index, (int) zones.size()))
                zones.erase (zones.begin() + index);
            core.sessionChanged (true);
        };

        for (const auto& p : passDefs)
        {
            auto* b = passButtons.add (new juce::TextButton());
            styleToggle (*b, p.label);
            b->setTooltip (p.tip);
            b->setToggleState ((z.passMask & p.bit) != 0, juce::dontSendNotification);
            const auto bit = p.bit;
            b->onClick = [this, b, bit]
            {
                if (b->getToggleState()) zone().passMask |= bit; else zone().passMask &= ~bit;
                changed();
            };
            addAndMakeVisible (b);
        }

        ccMaps.setText (ccMapText (z.ccMaps), false);
        ccMaps.setTextToShowWhenEmpty ("CC remap, e.g. 1>74", textOff);
        ccMaps.setTooltip ("Turn one controller into another for this device, e.g. \"1>74\" makes the mod wheel move the filter");
        ccMaps.setColour (juce::TextEditor::backgroundColourId, inset);
        ccMaps.setColour (juce::TextEditor::outlineColourId, border);
        ccMaps.setFont (fonts::mono (12.5f));
        ccMaps.onFocusLost = ccMaps.onReturnKey = [this]
        {
            zone().ccMaps = parseCcMaps (ccMaps.getText());
            ccMaps.setText (ccMapText (zone().ccMaps), false);
            changed();
        };

        for (auto* comp : std::initializer_list<juce::Component*> { &name, &src, &srcCh, &dst, &dstCh, &low, &high, &transpose,
                                                                   &velMin, &velMax, &curve, &fixed, &learn, &remove, &ccMaps })
            addAndMakeVisible (comp);
    }

    Zone& ZoneRow::zone()
    {
        auto& zones = core.session.song().zones;
        static Zone dummy;
        return juce::isPositiveAndBelow (index, (int) zones.size()) ? zones[(size_t) index] : dummy;
    }

    void ZoneRow::changed (bool rebuild)
    {
        core.sessionChanged (rebuild);
        if (auto* p = getParentComponent()) p->repaint();
    }

    void ZoneRow::resized()
    {
        auto r = getLocalBounds().reduced (14, 12);
        r.removeFromLeft (8);   // colour strip
        auto row1 = r.removeFromTop (28);
        remove.setBounds (row1.removeFromRight (28));
        row1.removeFromRight (8);
        name.setBounds (row1.removeFromLeft (140));
        row1.removeFromLeft (10);
        const int w = (row1.getWidth() - 3 * 6 - 24) / 4;
        src.setBounds (row1.removeFromLeft (w + 20)); row1.removeFromLeft (6);
        srcCh.setBounds (row1.removeFromLeft (w - 20)); row1.removeFromLeft (24);
        dst.setBounds (row1.removeFromLeft (w + 20)); row1.removeFromLeft (6);
        dstCh.setBounds (row1);

        r.removeFromTop (10);
        auto row2 = r.removeFromTop (42);
        const int sw = (row2.getWidth() - 7 * 6) / 8;
        for (auto* s : std::initializer_list<juce::Component*> { &low, &high, &transpose, &velMin, &velMax, &curve, &fixed })
        {
            s->setBounds (row2.removeFromLeft (sw));
            row2.removeFromLeft (6);
        }
        learn.setBounds (row2.withTrimmedTop (14));

        r.removeFromTop (10);
        auto row3 = r.removeFromTop (28);
        ccMaps.setBounds (row3.removeFromRight (180));
        row3.removeFromRight (10);
        const int bw = juce::jmin (78, (row3.getWidth() - 7 * 4) / 8);
        for (auto* b : passButtons) { b->setBounds (row3.removeFromLeft (bw)); row3.removeFromLeft (4); }
    }

    void ZoneRow::paint (juce::Graphics& g)
    {
        drawPanel (g, getLocalBounds().toFloat());
        auto strip = getLocalBounds().reduced (12, 14).removeFromLeft (3).toFloat();
        g.setColour (zoneColour (index));
        g.fillRoundedRectangle (strip, 1.5f);

        // arrow between source and destination
        const auto a = srcCh.getBounds(), b = dst.getBounds();
        const float y = (float) a.getCentreY(), x0 = (float) a.getRight() + 5.0f, x1 = (float) b.getX() - 5.0f;
        juce::Path arrow;
        arrow.startNewSubPath (x0, y); arrow.lineTo (x1, y);
        arrow.startNewSubPath (x1 - 4.0f, y - 4.0f); arrow.lineTo (x1, y); arrow.lineTo (x1 - 4.0f, y + 4.0f);
        g.setColour (good);
        g.strokePath (arrow, juce::PathStrokeType (1.3f));

        if (! core.isOutputOnline (zone().dstPort) && zone().dstPort.isNotEmpty())
        {
            g.setColour (danger);
            g.setFont (fonts::ui (11.5f));
            g.drawText ("Device offline", dst.getBounds().translated (0, -16).withHeight (14), juce::Justification::centredLeft);
        }
    }

    // =====================================================================================

    ControlRow::ControlRow (AppCore& c, int i) : core (c), index (i)
    {
        const auto& ctl = core.session.controls[(size_t) i];
        for (int a = 0; a <= (int) Action::muteDevice; ++a) action.addItem (actionName ((Action) a), a + 1);
        action.setSelectedId ((int) ctl.action + 1, juce::dontSendNotification);
        action.onChange = [this]
        {
            core.session.controls[(size_t) index].action = (Action) (action.getSelectedId() - 1);
            param.setVisible (core.session.controls[(size_t) index].action == Action::muteDevice);
            resized();
            core.sessionChanged (false);
        };
        param.addItemList (core.outputNames(), 1);
        param.setText (ctl.param, juce::dontSendNotification);
        param.setTextWhenNothingSelected ("Which device");
        param.onChange = [this] { core.session.controls[(size_t) index].param = param.getText(); core.sessionChanged (false); };
        styleToggle (block, "Block");
        block.setToggleState (ctl.block, juce::dontSendNotification);
        block.setTooltip ("On: the pad or key only controls MIDI Doctor and plays no sound. Off: it does both.");
        block.onClick = [this] { core.session.controls[(size_t) index].block = block.getToggleState(); core.sessionChanged (true); };

        remove.onClick = [this]
        {
            auto& v = core.session.controls;
            if (juce::isPositiveAndBelow (index, (int) v.size())) v.erase (v.begin() + index);
            core.sessionChanged (true);
        };
        for (auto* comp : std::initializer_list<juce::Component*> { &action, &param, &block, &remove }) addAndMakeVisible (comp);
        param.setVisible (ctl.action == Action::muteDevice);
    }

    void ControlRow::resized()
    {
        auto r = getLocalBounds().reduced (12, 10);
        r.removeFromTop (22);
        auto row = r.removeFromTop (28);
        remove.setBounds (row.removeFromRight (28)); row.removeFromRight (6);
        block.setBounds (row.removeFromRight (58)); row.removeFromRight (6);
        if (param.isVisible()) { param.setBounds (row.removeFromRight (row.getWidth() / 2)); row.removeFromRight (6); }
        action.setBounds (row);
    }

    void ControlRow::paint (juce::Graphics& g)
    {
        drawPanel (g, getLocalBounds().toFloat());
        const auto& ctl = core.session.controls[(size_t) index];
        auto r = getLocalBounds().reduced (12, 10).removeFromTop (18);
        juce::String what = (ctl.srcPort.isEmpty() ? juce::String ("Any input") : ctl.srcPort) + juce::String::fromUTF8 (" · ")
                          + (ctl.isNote ? "Note " + noteText (ctl.number, core.describeOptions.middleCOctave) : "CC " + juce::String (ctl.number))
                          + (ctl.channel > 0 ? juce::String::fromUTF8 (" · ch ") + juce::String (ctl.channel) : juce::String());
        g.setColour (text);
        g.setFont (fonts::ui (13.0f, true));
        g.drawText (what, r, juce::Justification::centredLeft, true);
    }

    // =====================================================================================

    ZonesPage::ZonesPage (AppCore& c) : core (c), keyboard (c)
    {
        addAndMakeVisible (keyboard);
        zoneView.setViewedComponent (&zoneHolder, false);
        zoneView.setScrollBarsShown (true, false);
        controlView.setViewedComponent (&controlHolder, false);
        controlView.setScrollBarsShown (true, false);
        addAndMakeVisible (zoneView);
        addAndMakeVisible (controlView);

        addZone.onClick = [this]
        {
            Zone z;
            z.name = "Zone " + juce::String ((int) core.session.song().zones.size() + 1);
            const auto ins = core.inputNames();
            if (ins.size() == 1) z.srcPort = ins[0];
            const auto outs = core.outputNames();
            if (! outs.isEmpty()) z.dstPort = outs[juce::jmin ((int) core.session.song().zones.size(), outs.size() - 1)];
            core.session.song().zones.push_back (z);
            core.sessionChanged (true);
        };
        copyZones.onClick = [this]
        {
            auto& s = core.session;
            if (s.currentSong <= 0) return;
            s.song().zones = s.songs[(size_t) s.currentSong - 1].zones;
            core.sessionChanged (true);
        };
        learnControl.onClick = [this]
        {
            learnControl.setButtonText (juce::String::fromUTF8 ("Press a pad, key or button…"));
            core.beginLearn ([this] (int port, bool isNote, int ch, int number)
            {
                learnControl.setButtonText ("+ Learn control");
                LiveControl lc;
                lc.srcPort = core.portName (port); lc.isNote = isNote; lc.channel = ch; lc.number = number;
                lc.action = Action::nextSong;
                core.session.controls.push_back (lc);
                core.sessionChanged (true);
            });
        };
        stylePrimary (addZone);
        stylePrimary (learnControl);
        for (auto* b : { &addZone, &copyZones, &learnControl }) addAndMakeVisible (b);

        core.addChangeListener (this);
        rebuild();
        startTimerHz (30);
    }

    ZonesPage::~ZonesPage() { core.removeChangeListener (this); }

    juce::String ZonesPage::signature() const
    {
        const auto& s = core.session;
        return juce::String (s.currentSong) + "|" + juce::String ((int) s.song().zones.size()) + "|"
             + juce::String ((int) s.controls.size()) + "|" + core.inputNames().joinIntoString (",") + "|"
             + core.outputNames().joinIntoString (",") + "|" + juce::String (core.describeOptions.middleCOctave);
    }

    void ZonesPage::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        if (signature() != lastSignature) rebuild();
        repaint();
    }

    void ZonesPage::rebuild()
    {
        lastSignature = signature();
        zoneRows.clear();
        controlRows.clear();
        for (int i = 0; i < (int) core.session.song().zones.size(); ++i)
            zoneHolder.addAndMakeVisible (zoneRows.add (new ZoneRow (core, i)));
        for (int i = 0; i < (int) core.session.controls.size(); ++i)
            controlHolder.addAndMakeVisible (controlRows.add (new ControlRow (core, i)));
        copyZones.setEnabled (core.session.currentSong > 0);
        resized();
    }

    void ZonesPage::timerCallback()
    {
        if (isShowing()) keyboard.repaint();
    }

    void ZonesPage::resized()
    {
        auto r = getLocalBounds().reduced (16);
        controlsArea = r.removeFromRight (330);
        r.removeFromRight (16);
        const int lanes = juce::jlimit (1, 6, (int) core.session.song().zones.size());
        keyboardArea = r.removeFromTop (30 + lanes * 18 + 6 + 96 + 20);
        keyboard.setBounds (keyboardArea.reduced (16).withTrimmedTop (22));
        r.removeFromTop (14);

        auto bar = r.removeFromTop (30);
        addZone.setBounds (bar.removeFromLeft (100));
        bar.removeFromLeft (8);
        copyZones.setBounds (bar.removeFromLeft (190));
        r.removeFromTop (10);
        zonesArea = r;
        zoneView.setBounds (r);
        const int w = zoneView.getWidth() - zoneView.getScrollBarThickness() - 2;
        for (int i = 0; i < zoneRows.size(); ++i)
            zoneRows[i]->setBounds (0, i * (ZoneRow::height + 10), w, ZoneRow::height);
        zoneHolder.setSize (w, juce::jmax (1, zoneRows.size() * (ZoneRow::height + 10)));

        auto c = controlsArea.reduced (14);
        c.removeFromTop (24);
        c.removeFromTop (44);   // explanation text
        learnControl.setBounds (c.removeFromTop (32));
        c.removeFromTop (10);
        controlView.setBounds (c);
        const int cw = controlView.getWidth() - controlView.getScrollBarThickness() - 2;
        for (int i = 0; i < controlRows.size(); ++i)
            controlRows[i]->setBounds (0, i * (ControlRow::height + 8), cw, ControlRow::height);
        controlHolder.setSize (cw, juce::jmax (1, controlRows.size() * (ControlRow::height + 8)));
    }

    void ZonesPage::paint (juce::Graphics& g)
    {
        g.fillAll (background);
        drawPanel (g, keyboardArea.toFloat());
        drawPanel (g, controlsArea.toFloat());

        auto kt = keyboardArea.reduced (16).removeFromTop (16);
        drawLabel (g, "Zones " + juce::String::fromUTF8 ("· ") + juce::String (core.session.currentSong + 1) + " "
                      + core.session.song().name, kt);
        g.setFont (fonts::ui (12.0f));
        g.setColour (label);
        g.drawText (core.session.song().zones.empty()
                        ? juce::String ("No zones yet: nothing is routed in this song. Add a zone to play a device from your controller.")
                        : juce::String ("Pressed keys light up in their zone colour. Zones change with the song."),
                    kt, juce::Justification::centredRight, true);

        auto ct = controlsArea.reduced (14);
        drawLabel (g, "Live controls", ct.removeFromTop (18));
        ct.removeFromTop (6);
        g.setFont (fonts::ui (12.0f));
        g.setColour (textMuted);
        g.drawFittedText ("A pad, pedal or key that drives MIDI Doctor: next song, start/stop, tap tempo, mute a device.",
                          ct.removeFromTop (38), juce::Justification::topLeft, 3);
        if (core.session.controls.empty())
        {
            g.setColour (textOff);
            g.drawFittedText ("Laptop keys always work: Space or Right = next song, Left = previous, Return = start/stop, T = tap.",
                              controlView.getBounds().removeFromTop (60), juce::Justification::topLeft, 3);
        }
    }
}
