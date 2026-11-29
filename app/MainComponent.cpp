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
        addChildComponent (soundcheck);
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
        recButton.setClickingTogglesState (false);
        recButton.getProperties().set ("caps", true);
        recButton.onClick = [this] { core.setRecording (! core.recorder.isEnabled()); updateRecButton(); };
        updateRecButton();
        for (auto* b : { &menuButton, &stageButton, &panicButton, &recButton }) addAndMakeVisible (b);

        keepKeysForApp (*this);
        tab = (Tab) juce::jlimit (0, numTabs - 1, settings.getIntValue ("tab", 0));
        showTab (tab);
       #if BR41NROD_SELFTEST
        demoScene = juce::SystemStats::getEnvironmentVariable ("BR41NROD_DEMO", {});
        demoStart = nowMs();
        if (demoScene == "zones" || demoScene == "arp") showTab (Tab::zones);
        else if (demoScene == "monitor") showTab (Tab::monitor);
        else if (demoScene == "soundcheck") showTab (Tab::soundcheck);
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
        soundcheck.setVisible (t == Tab::soundcheck);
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
        m.addSectionHeader ("Live");
        m.addItem ("Show recorder (one MIDI file per song)", true, core.recorder.isEnabled(), [this] { core.setRecording (! core.recorder.isEnabled()); updateRecButton(); });
        m.addItem (juce::String::fromUTF8 ("Open recordings folder"), [this]
        {
            auto f = core.recorder.folder();
            f.createDirectory();
            f.startAsProcess();
        });
        m.addItem ("Phone remote", true, core.isPhoneRemoteOn(), [this] { core.setPhoneRemote (! core.isPhoneRemoteOn()); showTab (Tab::rig); });
        m.addItem ("New phone link (old QR codes stop working)", core.isPhoneRemoteOn(), false, [this] { core.newPhoneKey(); });
        m.addItem ("Soundcheck", [this] { showTab (Tab::soundcheck); soundcheck.check.runAll(); });
        m.addSeparator();
        m.addItem ("Monitor and note-name settings", [this] { monitor.showSettingsMenu (menuButton); });
        m.addSeparator();
        m.addSectionHeader ("Help & community");
        m.addItem ("Keyboard: Space / Right = next song, Left = previous, Return = start/stop, T = tap", false, false, nullptr);
        m.addItem (juce::String::fromUTF8 ("Bugs & ideas: Discord"), [] { juce::URL ("https://discord.gg/38wPnGZb7").launchInDefaultBrowser(); });
        m.addItem (juce::String::fromUTF8 ("Support BR41NROD on Ko-fi ♥"), [] { juce::URL ("https://ko-fi.com/swtdr34mz").launchInDefaultBrowser(); });
        m.addItem (juce::String::fromUTF8 ("Updates & manual"), [] { juce::URL ("https://github.com/swtdr34mz-afk/BR41NROD/releases").launchInDefaultBrowser(); });
        m.addItem ("About BR41NROD " + juce::String (JUCE_APPLICATION_VERSION_STRING) + " " + juce::String::fromUTF8 ("· SWTD AUDIO · free, no tracking"), false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton));
    }

    void MainComponent::updateRecButton()
    {
        const bool on = core.recorder.isEnabled(), taking = core.recorder.isTaking();
        const bool blink = taking && (juce::Time::getMillisecondCounter() / 600) % 2 == 0;
        recButton.setButtonText (on ? juce::String::fromUTF8 (taking ? (blink ? "● REC" : "○ REC") : "● REC") : juce::String ("REC"));
        recButton.getProperties().set ("edge", on ? juce::Colour (0xff6b2a2a).toString() : border.toString());
        recButton.setColour (juce::TextButton::buttonColourId, on ? juce::Colour (0xff1c0e0e) : well);
        recButton.setColour (juce::TextButton::textColourOffId, on ? (taking ? danger : dangerSoft.withAlpha (0.7f)) : label);
        recButton.setTooltip (on ? (taking ? "Recording this song as MIDI. Click to stop the show recorder." : "Show recorder is armed: it starts with the first note. Click to turn off.")
                                 : "Show recorder is off. Click to record every song you play as a MIDI file.");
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
        for (int i = 0; i < numTabs; ++i)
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
            else if (demoScene == "remote")
            {
                if (once (1, 0.8)) core.startStop();
                if (once (2, 1.6)) rig.phone.showBigQr();
                if (once (3, 5.2)) rig.phone.closeBigQr();
            }
            else if (demoScene == "arp")
            {
                if (once (1, 0.3)) zones.scrollToZone (1);
                if (once (2, 0.8)) core.startStop();
            }
            else if (demoScene == "soundcheck")
            {
                if (once (1, 0.5)) core.startStop();
                if (once (2, 3.6)) soundcheck.check.runAll();
                if (once (3, 6.2)) soundcheck.check.setHeard (0, true);
                if (once (4, 8.4)) soundcheck.check.setHeard (1, true);
                if (once (5, 10.6)) soundcheck.check.setHeard (2, true);
            }
        }
       #endif
        if (isShowing() && ! hasKeyboardFocus (true) && juce::Component::getCurrentlyModalComponent() == nullptr
            && juce::Process::isForegroundProcess())
            grabKeyboardFocus();
        keepKeysForApp (*this);   // pages add rows and tiles at runtime
        if (noticeUntil > 0 && nowMs() > noticeUntil) { notice.clear(); noticeUntil = 0; }
        updateRecButton();
        repaint (headerArea);
        repaint (navArea);
    }

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (72);
        navArea = r.removeFromTop (42);
        contentArea = r;
        for (auto* p : std::initializer_list<juce::Component*> { &rig, &zones, &soundcheck, &monitor }) p->setBounds (contentArea);
        stage.setBounds (getLocalBounds());

        auto h = headerArea.reduced (16, 17);
        panicButton.setBounds (h.removeFromRight (96));
        h.removeFromRight (8);
        stageButton.setBounds (h.removeFromRight (128));
        h.removeFromRight (8);
        menuButton.setBounds (h.removeFromRight (70));
        h.removeFromRight (8);
        recButton.setBounds (h.removeFromRight (70));

        // header boxes
        auto boxes = headerArea.withTrimmedLeft (260).withTrimmedRight (408);
        songBox = boxes.removeFromLeft (juce::jlimit (120, 260, boxes.getWidth() - 340));
        clockBox = boxes.removeFromLeft (190);
        rigBox = boxes.removeFromLeft (150);

        auto t = navArea.reduced (16, 0);
        const char* names[] = { "Rig", "Zones", "Soundcheck", "Monitor" };
        for (int i = 0; i < numTabs; ++i)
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


        // tabs
        g.setColour (chrome);
        g.fillRect (navArea);
        g.setColour (border);
        g.fillRect (navArea.withTop (navArea.getBottom() - 1));
        const char* names[] = { "Rig", "Zones", "Soundcheck", "Monitor" };
        for (int i = 0; i < numTabs; ++i)
        {
            const bool active = (int) tab == i;
            auto a = tabAreas[(size_t) i];
            g.setColour (active ? text : label);
            g.setFont (fonts::ui (13.5f, active));
            g.drawText (names[i], a, juce::Justification::centred);
            if (active) { g.setColour (good); g.fillRect (a.removeFromBottom (2).reduced (8, 0)); }
        }
        // right side of the tab bar: learn hint, notices, held notes, phone
        {
            auto n = navArea.reduced (16, 0).withLeft (tabAreas.back().getRight() + 24);
            const int held = core.heldNoteWarnings();
            const int phones = core.isPhoneRemoteOn() ? core.remote.connectedPhones() : 0;
            juce::String msg; juce::Colour c = goodSoft;
            if (core.isLearning()) { msg = juce::String::fromUTF8 ("Learning… press a key, pad or knob"); c = warn; }
            else if (notice.isNotEmpty()) msg = notice;
            else if (held > 0) { msg = juce::String (held) + (held == 1 ? " held note" : " held notes") + " (see Monitor)"; c = warn; }
            else if (phones > 0) { msg = juce::String::fromUTF8 ("● ") + juce::String (phones) + (phones == 1 ? " phone connected" : " phones connected"); c = label; }
            if (msg.isNotEmpty())
            {
                g.setColour (c);
                g.setFont (fonts::ui (12.5f));
                g.drawText (msg, n, juce::Justification::centredRight, true);
            }
        }
    }
}
