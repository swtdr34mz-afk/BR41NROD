#include "MainComponent.h"

namespace swtd::br41nrod
{
    using namespace swtd::colours;

    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    MainComponent::MainComponent (juce::PropertiesFile& settings) : core (settings)
    {
        setLookAndFeel (&lnf);
        setWantsKeyboardFocus (true);

        core.onEvents = [this] (const std::vector<MidiEvent>& events) { monitor.addEvents (events); };
        core.engine.onSent = [this] (const MidiEvent& e) { monitor.addSentEvent (e); };
        core.onNotice = [this] (const juce::String& n) { notice = n; noticeUntil = nowMs() + 4000.0; repaint (headerArea); };
        core.addChangeListener (this);

        addChildComponent (rig);
        addChildComponent (zones);
        addChildComponent (monitor);
        addChildComponent (stage);
        stage.onLeave = [this] { setStageMode (false); };

        menuButton.onClick = [this] { showMenu(); };
        stageButton.getProperties().set ("caps", true);
        stageButton.getProperties().set ("edge", juce::Colour (0xff5a2226).toString());
        stageButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a0d0e));
        stageButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff6b6b));
        stageButton.setTooltip ("Red-on-black live view with huge type and a lock against stray clicks");
        stageButton.onClick = [this] { setStageMode (true); };
        styleDanger (panicButton);
        panicButton.setTooltip ("All notes off, all sound off and sustain off everywhere (Ctrl/Cmd + Shift + P)");
        panicButton.onClick = [this] { core.panic(); };
        for (auto* b : { &menuButton, &stageButton, &panicButton }) addAndMakeVisible (b);

        keepKeysForApp (*this);
        tab = (Tab) juce::jlimit (0, 2, settings.getIntValue ("tab", 0));
        showTab (tab);
       #if BR41NROD_SELFTEST
        demoScene = juce::SystemStats::getEnvironmentVariable ("BR41NROD_DEMO", {});
        demoStart = nowMs();
        if (demoScene == "zones") showTab (Tab::zones);
        else if (demoScene == "monitor") showTab (Tab::monitor);
        else if (demoScene == "stage") setStageMode (true);
        else if (demoScene.isNotEmpty()) showTab (Tab::rig);
       #endif
        setSize (1280, 820);
        startTimerHz (15);
    }

    MainComponent::~MainComponent()
    {
        core.settings.setValue ("tab", (int) tab);
        core.removeChangeListener (this);
        setLookAndFeel (nullptr);
    }

    void MainComponent::showTab (Tab t)
    {
        tab = t;
        rig.setVisible (t == Tab::rig);
        zones.setVisible (t == Tab::zones);
        monitor.setVisible (t == Tab::monitor);
        repaint();
    }

    void MainComponent::setStageMode (bool on)
    {
        stage.setVisible (on);
        if (on) { stage.setLocked (true); stage.toFront (false); }
        grabKeyboardFocus();
        repaint();
    }

    void MainComponent::showMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Setlist");
        m.addItem ("Rename setlist", [this]
        {
            auto* aw = new juce::AlertWindow ("Rename setlist", {}, juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor ("name", core.session.setlistName);
            aw->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int r)
            {
                if (r == 1 && aw->getTextEditorContents ("name").trim().isNotEmpty())
                { core.session.setlistName = aw->getTextEditorContents ("name").trim(); core.sessionChanged (false); }
            }), true);
        });
        m.addItem (juce::String::fromUTF8 ("Save setlist as…"), [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Save setlist", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile (core.session.setlistName + ".br41nrod.json"), "*.json");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                if (fc.getResult() != juce::File() && ! core.exportSetlist (fc.getResult()))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save failed", "Could not write " + fc.getResult().getFullPathName());
            });
        });
        m.addItem (juce::String::fromUTF8 ("Open setlist…"), [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Open setlist", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.json");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                juce::String error;
                if (fc.getResult() != juce::File() && ! core.importSetlist (fc.getResult(), error))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open setlist", error);
            });
        });
        m.addSeparator();
        juce::PopupMenu monitorMenu;
        m.addItem ("Monitor and note-name settings", [this] { monitor.showSettingsMenu (menuButton); });
        m.addSeparator();
        m.addItem ("Keyboard: Space / Right = next song, Left = previous, Return = start/stop, T = tap", false, false, nullptr);
        m.addItem ("About BR41NROD " + juce::String (JUCE_APPLICATION_VERSION_STRING) + " " + juce::String::fromUTF8 ("· SWTD AUDIO"), false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton));
    }

    bool MainComponent::keyPressed (const juce::KeyPress& k)
    {
        const auto code = k.getKeyCode();
        const auto mods = k.getModifiers();
        if (k == juce::KeyPress ('p', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) { core.panic(); return true; }
        if (mods.isCommandDown() || mods.isAltDown()) return false;
        if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::rightKey) { core.nextSong(); return true; }
        if (code == juce::KeyPress::leftKey) { core.previousSong(); return true; }
        if (code == juce::KeyPress::returnKey) { core.startStop(); return true; }
        if (code == 'T' || code == 't') { core.tapTempo(); return true; }
        if (code == 'L' || code == 'l') return true;   // used by the stage lock (hold)
        if (code == juce::KeyPress::escapeKey && stage.isVisible() && ! stage.isLocked()) { setStageMode (false); return true; }
        return false;
    }

    void MainComponent::mouseUp (const juce::MouseEvent& e)
    {
        for (int i = 0; i < 3; ++i)
            if (tabAreas[(size_t) i].contains (e.getPosition())) { showTab ((Tab) i); return; }
    }

    void MainComponent::timerCallback()
    {
       #if BR41NROD_SELFTEST
        if (demoScene.isNotEmpty())
        {
            const double t = (nowMs() - demoStart) / 1000.0;
            auto once = [this, t] (int step, double at) { if (t >= at && demoStep < step) { demoStep = step; return true; } return false; };
            if (demoScene == "rig")
            {
                if (once (1, 2.0)) core.startStop();
                if (once (2, 9.0)) core.nextSong();
            }
            else if (demoScene == "stage")
            {
                if (once (1, 1.0)) core.startStop();
                if (once (2, 7.0)) { core.demoLost.insert ("MPC XL"); core.sendChangeMessage(); }
                if (once (3, 13.0)) { core.demoLost.clear(); core.sendChangeMessage(); }
            }
            else if (demoScene == "monitor")
            {
                if (once (1, 0.5)) core.startStop();
            }
        }
       #endif
        if (isShowing() && ! hasKeyboardFocus (true) && juce::Component::getCurrentlyModalComponent() == nullptr
            && juce::Process::isForegroundProcess())
            grabKeyboardFocus();
        keepKeysForApp (*this);   // pages add rows and tiles at runtime
        if (noticeUntil > 0 && nowMs() > noticeUntil) { notice.clear(); noticeUntil = 0; }
        repaint (headerArea);
    }

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (72);
        navArea = r.removeFromTop (42);
        contentArea = r;
        for (auto* p : std::initializer_list<juce::Component*> { &rig, &zones, &monitor }) p->setBounds (contentArea);
        stage.setBounds (getLocalBounds());

        auto h = headerArea.reduced (16, 17);
        panicButton.setBounds (h.removeFromRight (96));
        h.removeFromRight (8);
        stageButton.setBounds (h.removeFromRight (128));
        h.removeFromRight (8);
        menuButton.setBounds (h.removeFromRight (70));

        // header boxes
        auto boxes = headerArea.withTrimmedLeft (260).withTrimmedRight (330);
        songBox = boxes.removeFromLeft (juce::jmin (260, boxes.getWidth() / 2));
        clockBox = boxes.removeFromLeft (190);
        rigBox = boxes.removeFromLeft (150);

        auto t = navArea.reduced (16, 0);
        const char* names[] = { "Rig", "Zones", "Monitor" };
        for (int i = 0; i < 3; ++i)
        {
            const int w = juce::String (names[i]).length() * 9 + 30;
            tabAreas[(size_t) i] = t.removeFromLeft (w);
        }
    }

    void MainComponent::paint (juce::Graphics& g)
    {
        g.fillAll (background);

        // header strip with separated cells
        g.setColour (chrome);
        g.fillRect (headerArea);
        g.setColour (border);
        g.fillRect (headerArea.withTop (headerArea.getBottom() - 1));
        for (auto b : { songBox, clockBox, rigBox })
            g.fillRect (b.getX(), headerArea.getY() + 12, 1, headerArea.getHeight() - 24);

        // brand
        auto brand = headerArea.reduced (20, 0).removeFromLeft (230);
        auto logo = brand.removeFromLeft (32).withSizeKeepingCentre (32, 32).toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (logo, 5.0f);
        g.setColour (borderHi);
        g.drawRoundedRectangle (logo.reduced (0.5f), 5.0f, 1.0f);
        juce::Path pulse;
        const auto lx = logo.getX(), ly = logo.getY();
        pulse.startNewSubPath (lx + 6, ly + 17); pulse.lineTo (lx + 11.5f, ly + 17); pulse.lineTo (lx + 14, ly + 10);
        pulse.lineTo (lx + 18.5f, ly + 23); pulse.lineTo (lx + 21, ly + 17); pulse.lineTo (lx + 26, ly + 17);
        g.setColour (good);
        g.strokePath (pulse, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        brand.removeFromLeft (12);
        auto topLine = brand.removeFromTop (brand.getHeight() / 2).withTrimmedTop (8);
        drawLabel (g, "SWTD AUDIO", topLine, juce::Justification::bottomLeft, swtd::colours::brand);
        g.setColour (text);
        g.setFont (fonts::ui (19.0f, true).withExtraKerningFactor (0.14f));
        g.drawText ("BR41NROD", brand.withTrimmedBottom (6), juce::Justification::topLeft);

        // song
        {
            auto b = songBox.reduced (18, 13);
            const auto& s = core.session;
            drawLabel (g, "Song " + juce::String (s.currentSong + 1).paddedLeft ('0', 2) + " / " + juce::String ((int) s.songs.size()).paddedLeft ('0', 2), b.removeFromTop (14));
            g.setColour (text);
            g.setFont (fonts::ui (17.0f, true));
            g.drawText (s.song().name, b.removeFromTop (22), juce::Justification::centredLeft, true);
            g.setColour (label);
            g.setFont (fonts::ui (11.5f));
            const int ni = s.currentSong + 1;
            g.drawText (ni < (int) s.songs.size() ? "Next: " + s.songs[(size_t) ni].name : juce::String ("Last song of the set"), b, juce::Justification::centredLeft, true);
        }

        // clock
        {
            auto b = clockBox.reduced (18, 13);
            drawLabel (g, core.engine.isTransportRunning() ? "Master clock  playing" : "Master clock", b.removeFromTop (14));
            g.setColour (good);
            g.setFont (fonts::mono (26.0f));
            g.drawText (juce::String (core.engine.getTempo(), 1), b.removeFromLeft (80), juce::Justification::centredLeft);
            const auto ticks = core.engine.ticksSinceStart();
            const auto bb = barBeatFromTicks (ticks);
            auto beats = b.withSizeKeepingCentre (b.getWidth(), 10);
            for (int i = 1; i <= 4; ++i)
            {
                auto cell = beats.removeFromLeft (10).toFloat();
                beats.removeFromLeft (5);
                g.setColour (ticks >= 0 && bb.beat == i ? good : juce::Colour (0xff1f3a2b));
                g.fillRoundedRectangle (cell, 2.0f);
            }
        }

        // rig status
        {
            auto b = rigBox.reduced (18, 13);
            int online = 0, total = 0;
            for (const auto& n : core.outputNames()) { ++total; if (core.isOutputOnline (n)) ++online; }
            const bool lost = ! core.lostDevices().empty();
            drawLabel (g, "Rig", b.removeFromTop (14));
            const auto led = lost || (total > 0 && online == 0) ? danger : (online < total ? warn : good);
            drawLed (g, { (float) b.getX() + 5.0f, (float) b.getCentreY() }, 9.0f, led, total > 0);
            g.setColour (lost ? dangerSoft : text);
            g.setFont (fonts::mono (14.0f));
            g.drawText (juce::String (online) + " / " + juce::String (total) + " online", b.withTrimmedLeft (18), juce::Justification::centredLeft);
        }

        // notice / learn hint between the boxes and the buttons
        {
            auto n = headerArea.withLeft (rigBox.getRight() + 16).withRight (menuButton.getX() - 16);
            juce::String msg = core.isLearning() ? juce::String::fromUTF8 ("Learning… press a key, pad or knob") : notice;
            if (msg.isNotEmpty() && n.getWidth() > 60)
            {
                g.setColour (core.isLearning() ? warn : goodSoft);
                g.setFont (fonts::ui (12.5f));
                g.drawFittedText (msg, n, juce::Justification::centredRight, 2);
            }
        }

        // tabs
        g.setColour (chrome);
        g.fillRect (navArea);
        g.setColour (border);
        g.fillRect (navArea.withTop (navArea.getBottom() - 1));
        const char* names[] = { "Rig", "Zones", "Monitor" };
        for (int i = 0; i < 3; ++i)
        {
            const bool active = (int) tab == i;
            auto a = tabAreas[(size_t) i];
            g.setColour (active ? text : label);
            g.setFont (fonts::ui (13.5f, active));
            g.drawText (names[i], a, juce::Justification::centred);
            if (active) { g.setColour (good); g.fillRect (a.removeFromBottom (2).reduced (8, 0)); }
        }
        const int held = core.heldNoteWarnings();
        if (held > 0)
        {
            g.setColour (warn);
            g.setFont (fonts::ui (12.0f));
            g.drawText (juce::String (held) + (held == 1 ? " held note" : " held notes") + " (see Monitor)",
                        navArea.reduced (16, 0), juce::Justification::centredRight);
        }
    }
}
