#include "RigPage.h"

#include "qrcodegen.hpp"

#include "Platform.h"

namespace swtd::br41nrod
{
    static const std::array<const char*, 6> roleNames { "Synth", "Sampler", "Drum machine", "Sequencer", "Effect", "Other" };

    using namespace swtd::colours;

    // =====================================================================================
    // DeviceTile
    // =====================================================================================

    DeviceTile::DeviceTile (AppCore& c, const juce::String& name) : portName (name), core (c)
    {
        for (int i = 0; i < (int) roleNames.size(); ++i) role.addItem (TR (roleNames[(size_t) i]), i + 1);   // stored in English
        role.onChange = [this]
        {
            const int i = role.getSelectedId() - 1;
            if (i >= 0 && i < (int) roleNames.size()) core.session.device (portName).role = roleNames[(size_t) i];
            core.sessionChanged (false);
        };
        addAndMakeVisible (role);

        channel.setTooltip (TR ("MIDI channel this device listens on (used for program changes)"));
        channel.onChange = [this] (int v)
        {
            core.session.device (portName).channel = v;
            if (auto* pc = programEntry (false)) pc->channel = v;
            core.sessionChanged (false);
        };

        program.textFromValue = [] (int v) { return v == 0 ? juce::String::fromUTF8 ("—") : juce::String (v); };
        program.setTooltip (TR ("Program sent to this device when the current song starts (— = none)"));
        program.onChange = [this] (int v)
        {
            auto& song = core.session.song();
            if (v == 0)
            {
                song.programs.erase (std::remove_if (song.programs.begin(), song.programs.end(),
                                     [this] (const ProgramChange& p) { return p.portName == portName; }), song.programs.end());
            }
            else
            {
                auto* pc = programEntry (true);
                pc->program = v - 1;
                if (auto idx = core.engine.findPortByName (portName, false); idx >= 0)
                    core.engine.sendTo (idx, juce::MidiMessage::programChange (pc->channel, pc->program));   // hear it right away
            }
            core.sessionChanged (false);
        };

        offset.step = 10;   // 1 ms per click; SYNC0P sets tenths
        offset.textFromValue = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v / 10.0, v % 10 == 0 ? 0 : 1) + " " + TR ("ms"); };
        offset.setTooltip (TR ("Shift this device's clock. Positive = later, negative = earlier. Use it when a device plays late.") + "\n"
                           + TR ("SYNC0P measures it for you and sets it here."));
        offset.onChange = [this] (int v) { core.session.device (portName).clockOffsetMs = v / 10.0; core.sessionChanged (true); };

        styleToggle (clockButton, TR ("Clock"));
        clockButton.setTooltip (TR ("Send the master clock to this device"));
        clockButton.onClick = [this] { core.session.device (portName).clockOn = clockButton.getToggleState(); core.sessionChanged (true); };

        styleToggle (muteButton, TR ("Mute"));
        muteButton.getProperties().set ("edge", juce::Colour (0xff4a3a1a).toString());
        muteButton.onClick = [this]
        {
            const bool on = core.session.device (portName).muted;
            core.performAction (Action::muteDevice, portName);
            muteButton.setToggleState (! on, juce::dontSendNotification);
        };

        notesOffButton.setTooltip (TR ("All notes off on all 16 channels of this device"));
        notesOffButton.onClick = [this]
        {
            if (auto idx = core.engine.findPortByName (portName, false); idx >= 0)
                for (int ch = 1; ch <= 16; ++ch)
                {
                    core.engine.sendTo (idx, juce::MidiMessage::controllerEvent (ch, 64, 0));
                    core.engine.sendTo (idx, juce::MidiMessage::allNotesOff (ch));
                }
        };

        for (auto* comp : std::initializer_list<juce::Component*> { &channel, &program, &offset, &clockButton, &muteButton, &notesOffButton })
            addAndMakeVisible (comp);
        refresh();
    }

    ProgramChange* DeviceTile::programEntry (bool create)
    {
        auto& song = core.session.song();
        for (auto& p : song.programs) if (p.portName == portName) return &p;
        if (! create) return nullptr;
        ProgramChange pc;
        pc.portName = portName;
        pc.channel = core.session.device (portName).channel;
        song.programs.push_back (pc);
        return &song.programs.back();
    }

    void DeviceTile::refresh()
    {
        const auto* d = core.session.findDevice (portName);
        const DeviceSettings defaults;
        const auto& dev = d != nullptr ? *d : defaults;
        {
            int id = 0;
            for (int i = 0; i < (int) roleNames.size(); ++i) if (dev.role == roleNames[(size_t) i]) id = i + 1;
            if (id > 0) role.setSelectedId (id, juce::dontSendNotification); else role.setText (dev.role, juce::dontSendNotification);
        }
        channel.setValue (dev.channel);
        offset.setValue ((int) std::lround (dev.clockOffsetMs * 10.0));
        clockButton.setToggleState (dev.clockOn, juce::dontSendNotification);
        muteButton.setToggleState (dev.muted, juce::dontSendNotification);
        const auto* pc = programEntry (false);
        program.setValue (pc != nullptr ? pc->program + 1 : 0);
        repaint();
    }

    void DeviceTile::resized()
    {
        auto r = getLocalBounds().reduced (14, 12);
        r.removeFromTop (58);
        role.setBounds (r.removeFromTop (26));
        r.removeFromTop (10);
        auto row1 = r.removeFromTop (44);
        channel.setBounds (row1.removeFromLeft ((row1.getWidth() - 8) / 2));
        row1.removeFromLeft (8);
        program.setBounds (row1);
        r.removeFromTop (8);
        auto row2 = r.removeFromTop (44);
        offset.setBounds (row2.removeFromLeft ((row2.getWidth() - 8) / 2));
        row2.removeFromLeft (8);
        clockButton.setBounds (row2.withTrimmedTop (14));
        r.removeFromTop (10);
        auto row3 = r.removeFromTop (30);
        muteButton.setBounds (row3.removeFromLeft ((row3.getWidth() - 6) / 2));
        row3.removeFromLeft (6);
        notesOffButton.setBounds (row3);
    }

    void DeviceTile::paint (juce::Graphics& g)
    {
        drawPanel (g, getLocalBounds().toFloat());
        auto r = getLocalBounds().reduced (14, 12);
        const bool online = core.isOutputOnline (portName);
        const auto* d = core.session.findDevice (portName);
        const bool muted = d != nullptr && d->muted;

        double last = 0;
        for (const auto& p : core.ports) if (! p.isInput && p.name == portName) last = p.lastActivityMs;
        const bool active = online && core.now - last < 120.0;

        auto top = r.removeFromTop (16);
        drawLabel (g, online ? (muted ? TR ("Muted") : TR ("Online")) : TR ("Offline"), top, juce::Justification::centredLeft,
                   ! online ? danger : (muted ? warn : label));
        drawLed (g, { (float) top.getRight() - 4.0f, (float) top.getCentreY() }, 7.0f, online ? good : danger, active || ! online);

        g.setColour (online ? text : textOff);
        g.setFont (fonts::ui (18.0f, true));
        g.drawText (portName, r.removeFromTop (28), juce::Justification::centredLeft, true);

        // activity bar along the bottom
        auto bar = getLocalBounds().reduced (14, 0).removeFromBottom (6).withHeight (3).toFloat();
        g.setColour (key);
        g.fillRoundedRectangle (bar, 1.5f);
        if (active) { g.setColour (good); g.fillRoundedRectangle (bar, 1.5f); }
    }

    // =====================================================================================
    // RigPage
    // =====================================================================================

    RigPage::RigPage (AppCore& c) : core (c)
    {
        addAndMakeVisible (phone);
        songs.setRowHeight (36);
        songs.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        songs.setOutlineThickness (0);
        addAndMakeVisible (songs);

        addSong.onClick = [this]
        {
            Song s; s.name = TRF ("Song {0}", (int) core.session.songs.size() + 1); s.bpm = core.session.song().bpm;
            core.session.songs.insert (core.session.songs.begin() + core.session.currentSong + 1, s);
            core.selectSong (core.session.currentSong + 1);
        };
        dupSong.onClick = [this]
        {
            auto s = core.session.song(); s.name << " " << TR ("(copy)");
            core.session.songs.insert (core.session.songs.begin() + core.session.currentSong + 1, s);
            core.selectSong (core.session.currentSong + 1);
        };
        renameButton.onClick = [this] { renameSong(); };
        deleteSong.onClick = [this]
        {
            if (core.session.songs.size() <= 1) return;
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle (TR ("Delete song")).withMessage (TRF ("Delete \"{0}\"?", core.session.song().name))
                .withButton (TR ("Delete")).withButton (TR ("Cancel")),
                [this] (int result)
                {
                    if (result != 1) return;
                    core.session.songs.erase (core.session.songs.begin() + core.session.currentSong);
                    core.selectSong (juce::jmin (core.session.currentSong, (int) core.session.songs.size() - 1));
                });
        };
        upButton.onClick = [this]
        {
            auto& s = core.session; if (s.currentSong <= 0) return;
            std::swap (s.songs[(size_t) s.currentSong], s.songs[(size_t) s.currentSong - 1]);
            --s.currentSong; core.sessionChanged (false);
        };
        downButton.onClick = [this]
        {
            auto& s = core.session; if (s.currentSong >= (int) s.songs.size() - 1) return;
            std::swap (s.songs[(size_t) s.currentSong], s.songs[(size_t) s.currentSong + 1]);
            ++s.currentSong; core.sessionChanged (false);
        };
        prevButton.onClick = [this] { core.previousSong(); };
        nextButton.onClick = [this] { core.nextSong(); };
        stylePrimary (nextButton);
        upButton.setTooltip (TR ("Move song up"));
        downButton.setTooltip (TR ("Move song down"));
        for (auto* b : { &addSong, &dupSong, &renameButton, &deleteSong, &upButton, &downButton, &prevButton, &nextButton })
            addAndMakeVisible (b);

        viewport.setViewedComponent (&tileHolder, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        minus.onClick = [this] { core.setSongTempo (std::round (core.engine.getTempo()) - 1.0); };
        plus.onClick  = [this] { core.setSongTempo (std::round (core.engine.getTempo()) + 1.0); };
        tapButton.onClick = [this] { core.tapTempo(); };
        tapButton.setTooltip (TR ("Tap a few times in tempo (key T)"));
        nudgeBack.onClick = [this] { core.engine.nudgeClock (5.0); };
        nudgeFwd.onClick  = [this] { core.engine.nudgeClock (-5.0); };
        nudgeBack.setTooltip (TR ("Nudge: shift the clock 5 ms later, to line up with a band or drummer"));
        nudgeFwd.setTooltip (TR ("Nudge: shift the clock 5 ms earlier"));
        startButton.onClick = [this] { if (! core.engine.isTransportRunning()) core.startStop(); };
        stopButton.onClick = [this] { core.stopAll(); };
        stylePrimary (startButton);
        styleToggle (whileStopped, TR ("Clock runs while stopped"));
        whileStopped.setToggleState (core.session.clockWhileStopped, juce::dontSendNotification);
        whileStopped.setTooltip (TR ("Keep sending clock after Stop, so devices show the tempo"));
        whileStopped.onClick = [this] { core.session.clockWhileStopped = whileStopped.getToggleState(); core.sessionChanged (false); };
        for (auto* b : { &minus, &tapButton, &plus, &nudgeBack, &nudgeFwd, &startButton, &stopButton, &whileStopped })
            addAndMakeVisible (b);

        // Groove: shuffle or the feel of a real drummer, for every device on the master clock
        grooveBox.box.setTooltip (TR ("Shuffle or the feel of a real drummer for the master clock: every clocked device and the arps play with it. Load a played MIDI groove (or a groove template exported as MIDI from Cubase, Nuendo or Logic) or a breakbeat WAV."));
        grooveBox.box.onChange = [this]
        {
            const int id = grooveBox.box.getSelectedId();
            if (id == 10) { refreshGroove(); loadGrooveFile(); return; }
            if (id < 1 || id > 4) return;
            core.session.song().groove.mode = id - 1;
            core.applyGroove();
            core.sessionChanged (false);
            refreshGroove();
        };
        swing.textFromValue = [] (int v) { return juce::String (v) + " %"; };
        swing.setTooltip (TR ("50 % = straight, 66 % = triplet shuffle, 75 % = hard shuffle"));
        swing.onChange = [this] (int v) { core.session.song().groove.swing = v; core.applyGroove(); core.sessionChanged (false); };
        grooveAmount.textFromValue = [] (int v) { return juce::String (v) + " %"; };
        grooveAmount.step = 5;
        grooveAmount.setTooltip (TR ("How much of the drummer's feel is used"));
        grooveAmount.onChange = [this] (int v) { core.session.song().groove.amount = v; core.applyGroove(); core.sessionChanged (false); };
        addAndMakeVisible (grooveBox);
        addChildComponent (swing);
        addChildComponent (grooveAmount);
        refreshGroove();

        styleToggle (keepAwake, TR ("Keep laptop awake"));
        keepAwake.setToggleState (core.session.keepAwake, juce::dontSendNotification);
        keepAwake.setTooltip (TR ("No sleep and no screen saver while BR41NROD is open"));
        keepAwake.onClick = [this] { core.setKeepAwake (keepAwake.getToggleState()); core.sessionChanged (false); };
        addAndMakeVisible (keepAwake);

        core.addChangeListener (this);
        rebuildTiles();
        startTimerHz (20);
    }

    RigPage::~RigPage() { core.removeChangeListener (this); }

    void RigPage::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        songs.updateContent();
        songs.repaint();
        if (core.outputNames() != tileNames) rebuildTiles();
        else for (auto* t : tiles) t->refresh();
        whileStopped.setToggleState (core.session.clockWhileStopped, juce::dontSendNotification);
        refreshGroove();
        keepAwake.setToggleState (core.session.keepAwake, juce::dontSendNotification);
        repaint();
    }

    void RigPage::refreshGroove()
    {
        const auto& g = core.session.song().groove;
        auto& b = grooveBox.box;
        b.clear (juce::dontSendNotification);
        b.addItem (TR ("Straight"), 1);
        b.addItem (TR ("Shuffle 8th"), 2);
        b.addItem (TR ("Shuffle 16th"), 3);
        if (g.name.isNotEmpty()) b.addItem (TRF ("Feel: {0}", g.name), 4);
        b.addSeparator();
        b.addItem (TR ("Load feel from MIDI or WAV…"), 10);
        b.setSelectedId (g.mode == GrooveSettings::feel && g.name.isEmpty() ? 1 : g.mode + 1, juce::dontSendNotification);
        swing.setValue (g.swing);
        grooveAmount.setValue (g.amount);
        const bool isShuffle = g.mode == GrooveSettings::shuffle8 || g.mode == GrooveSettings::shuffle16;
        swing.setVisible (isShuffle || g.mode == GrooveSettings::straight);
        swing.setEnabled (isShuffle);
        swing.setAlpha (isShuffle ? 1.0f : 0.4f);
        grooveAmount.setVisible (g.mode == GrooveSettings::feel);
    }

    void RigPage::loadGrooveFile()
    {
        grooveChooser = std::make_unique<juce::FileChooser> (TR ("Load a groove: MIDI file or drum loop"),
                                                             juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                             "*.mid;*.midi;*.wav;*.aif;*.aiff;*.flac");
        grooveChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            juce::String message;
            const bool ok = core.loadGroove (f, message);
            refreshGroove();
            if (ok) { if (core.onNotice) core.onNotice (message); }
            else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TR ("No groove found"), message);
        });
    }

    void RigPage::rebuildTiles()
    {
        tileNames = core.outputNames();
        tiles.clear();
        for (const auto& n : tileNames)
            tileHolder.addAndMakeVisible (tiles.add (new DeviceTile (core, n)));
        resized();
    }

    void RigPage::renameSong()
    {
        auto* aw = new juce::AlertWindow (TR ("Rename song"), {}, juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("name", core.session.song().name);
        aw->addButton (TR ("Rename"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton (TR ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int result)
        {
            const auto name = aw->getTextEditorContents ("name").trim();
            if (result == 1 && name.isNotEmpty()) { core.session.song().name = name; core.sessionChanged (false); }
        }), true);
    }

    void RigPage::timerCallback()
    {
        if (! isShowing()) return;
        if (--batteryCountdown <= 0)
        {
            batteryCountdown = 200;   // every 10 s
            const auto b = platform::getBattery();
            onBattery = b.available && ! b.onPower;
            batteryText = b.available ? juce::String (b.percent) + " % " + (b.onPower ? TR ("· plugged in") : TR ("· on battery"))
                                      : (b.onPower ? TR ("Mains power") : juce::String::fromUTF8 ("—"));
           #if BR41NROD_SELFTEST
            if (core.demo) { batteryText = "87 % " + TR ("· plugged in"); onBattery = false; }   // simulated laptop for the demo
           #endif
        }
        for (auto* t : tiles) t->repaint();
        if (batteryCountdown % 10 == 0) phone.refresh();
        repaint (clockArea);
        repaint (safetyInfo);
    }

    // ---- songs list ------------------------------------------------------------------------

    int RigPage::getNumRows() { return (int) core.session.songs.size(); }

    void RigPage::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool)
    {
        if (! juce::isPositiveAndBelow (row, (int) core.session.songs.size())) return;
        const auto& s = core.session.songs[(size_t) row];
        const bool current = row == core.session.currentSong, next = row == core.session.currentSong + 1;
        auto r = juce::Rectangle<int> (0, 1, w, h - 2).toFloat();
        if (current)
        {
            g.setColour (goodWell); g.fillRoundedRectangle (r, 4.0f);
            g.setColour (goodEdge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        }
        else if (next)
        {
            g.setColour (borderHi); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        }
        auto t = juce::Rectangle<int> (10, 0, w - 20, h);
        g.setFont (fonts::mono (11.0f));
        g.setColour (label);
        g.drawText (juce::String (row + 1).paddedLeft ('0', 2), t.removeFromLeft (26), juce::Justification::centredLeft);
        g.drawText (juce::String (s.bpm, 1), t.removeFromRight (46), juce::Justification::centredRight);
        g.setFont (fonts::ui (13.5f, current));
        g.setColour (row < core.session.currentSong ? textOff : text);
        g.drawText (s.name, t, juce::Justification::centredLeft, true);
    }

    void RigPage::listBoxItemClicked (int row, const juce::MouseEvent&)
    {
        if (row != core.session.currentSong) core.selectSong (row);
    }

    // ---- layout ------------------------------------------------------------------------------

    void RigPage::resized()
    {
        auto r = getLocalBounds().reduced (16);
        setlistArea = r.removeFromLeft (270);
        r.removeFromLeft (16);
        clockArea = r.removeFromRight (290);
        r.removeFromRight (16);
        devicesArea = r;

        // Setlist
        auto s = setlistArea.reduced (14);
        s.removeFromTop (26);
        auto bottom = s.removeFromBottom (34);
        prevButton.setBounds (bottom.removeFromLeft (bottom.getWidth() / 3));
        bottom.removeFromLeft (6);
        nextButton.setBounds (bottom);
        s.removeFromBottom (10);
        auto edit2 = s.removeFromBottom (28);
        auto edit1 = s.removeFromBottom (28);
        s.removeFromBottom (10);
        const int q = (edit1.getWidth() - 12) / 3;
        addSong.setBounds (edit1.removeFromLeft (q)); edit1.removeFromLeft (6);
        dupSong.setBounds (edit1.removeFromLeft (q)); edit1.removeFromLeft (6);
        renameButton.setBounds (edit1);
        s.removeFromBottom (6);
        deleteSong.setBounds (edit2.removeFromLeft (q)); edit2.removeFromLeft (6);
        upButton.setBounds (edit2.removeFromLeft (q)); edit2.removeFromLeft (6);
        downButton.setBounds (edit2);
        songs.setBounds (s);

        // Devices
        viewport.setBounds (devicesArea.withTrimmedTop (30));
        const int w = viewport.getWidth() - viewport.getScrollBarThickness();
        const int cols = juce::jmax (1, (w + 12) / (240 + 12));
        const int tileW = (w - (cols - 1) * 12) / cols, tileH = 262;
        for (int i = 0; i < tiles.size(); ++i)
            tiles[i]->setBounds ((i % cols) * (tileW + 12), (i / cols) * (tileH + 12), tileW, tileH);
        tileHolder.setSize (w, juce::jmax (1, ((tiles.size() + cols - 1) / cols) * (tileH + 12)));

        // Clock panel
        auto c = clockArea;
        safetyArea = c.removeFromBottom (170);
        c.removeFromBottom (16);
        const bool roomy = c.getHeight() >= 294 + 16 + PhonePanel::fullHeight;   // clock panel needs at least 294
        phone.setBounds (c.removeFromBottom (roomy ? PhonePanel::fullHeight : PhonePanel::compactHeight));
        c.removeFromBottom (16);
        clockArea = c;
        auto ci = c.reduced (14);
        ci.removeFromTop (22);
        bpmArea = ci.removeFromTop (juce::jlimit (44, 76, ci.getHeight() - 200));
        ci.removeFromTop (8);
        beatArea = ci.removeFromTop (14);
        ci.removeFromTop (8);
        auto row = ci.removeFromTop (34);   // − TAP + | ◀ ▶ (nudge)
        const int unit = (row.getWidth() - 4 * 6 - 6) / 6;
        minus.setBounds (row.removeFromLeft (unit)); row.removeFromLeft (6);
        tapButton.setBounds (row.removeFromLeft (unit * 2)); row.removeFromLeft (6);
        plus.setBounds (row.removeFromLeft (unit)); row.removeFromLeft (12);
        nudgeBack.setBounds (row.removeFromLeft ((row.getWidth() - 6) / 2)); row.removeFromLeft (6);
        nudgeFwd.setBounds (row);
        ci.removeFromTop (8);
        auto grow = ci.removeFromTop (44);
        auto stepArea = grow.removeFromRight (grow.getWidth() * 2 / 5);
        grow.removeFromRight (6);
        grooveBox.setBounds (grow);
        swing.setBounds (stepArea);
        grooveAmount.setBounds (stepArea);
        ci.removeFromTop (8);
        auto row3 = ci.removeFromTop (38);
        startButton.setBounds (row3.removeFromLeft ((row3.getWidth() - 6) / 2)); row3.removeFromLeft (6);
        stopButton.setBounds (row3);
        ci.removeFromTop (8);
        whileStopped.setBounds (ci.removeFromTop (30));

        auto si = safetyArea.reduced (14);
        si.removeFromTop (24);
        keepAwake.setBounds (si.removeFromTop (30));
        si.removeFromTop (8);
        safetyInfo = si;
    }

    void RigPage::paint (juce::Graphics& g)
    {
        drawBackground (g, getLocalBounds().toFloat());
        drawPanel (g, setlistArea.toFloat());
        drawPanel (g, clockArea.toFloat());
        drawPanel (g, safetyArea.toFloat());

        auto sTitle = setlistArea.reduced (14).removeFromTop (18);
        drawLabel (g, TR ("Setlist"), sTitle);
        g.setFont (fonts::mono (11.0f));
        g.setColour (label);
        g.drawText (core.session.setlistName, sTitle, juce::Justification::centredRight, true);

        auto dTitle = devicesArea.withHeight (20);
        drawLabel (g, TR ("Rig · laptop as hub"), dTitle);
        g.setFont (fonts::ui (12.0f));
        g.setColour (label);
        g.drawText (tiles.isEmpty() ? TR ("No MIDI outputs yet. Connect a synth by USB or a MIDI interface.")
                                    : TR ("Every device with its channel, program for this song and clock"),
                    dTitle, juce::Justification::centredRight, true);

        // Clock
        drawLabel (g, TR ("Master clock · laptop"), clockArea.reduced (14).removeFromTop (18));
        auto display = bpmArea.toFloat();
        g.setColour (inset);
        g.fillRoundedRectangle (display, 4.0f);
        g.setColour (border);
        g.drawRoundedRectangle (display.reduced (0.5f), 4.0f, 1.0f);
        const bool running = core.engine.isTransportRunning();
        g.setColour (good);
        g.setFont (fonts::mono (44.0f));
        g.drawText (juce::String (core.engine.getTempo(), 1), bpmArea.reduced (14, 0), juce::Justification::centredLeft);
        {
            const auto gl = AppCore::grooveLabel (core.session.song().groove);
            if (gl.isNotEmpty())
                drawLabel (g, gl, bpmArea.reduced (14, 8), juce::Justification::topRight, warn);
        }
        drawLabel (g, running ? TR ("BPM  playing") : TR ("BPM  stopped"), bpmArea.reduced (14, 10), juce::Justification::bottomRight,
                   running ? goodSoft : label);

        const auto ticks = core.engine.ticksSinceStart();
        const auto bb = barBeatFromTicks (ticks);
        auto beats = beatArea;
        for (int i = 1; i <= 4; ++i)
        {
            auto cell = beats.removeFromLeft (14).toFloat();
            beats.removeFromLeft (6);
            const bool lit = ticks >= 0 && bb.beat == i;
            g.setColour (lit ? good : juce::Colour (0xff1f3a2b));
            g.fillRoundedRectangle (cell, 2.0f);
        }
        g.setFont (fonts::mono (11.0f));
        g.setColour (label);
        g.drawText (TRF ("Bar {0}", ticks >= 0 ? (int) bb.bar : 1), beats, juce::Justification::centredRight);

        // Safety
        drawLabel (g, TR ("Show safety"), safetyArea.reduced (14).removeFromTop (18));
        auto info = safetyInfo;
        auto line = [&] (const juce::String& name, const juce::String& value, bool ok)
        {
            auto l = info.removeFromTop (22);
            drawLed (g, { (float) l.getX() + 4.0f, (float) l.getCentreY() }, 6.0f, ok ? good : warn, true);
            g.setFont (fonts::ui (12.5f));
            g.setColour (text);
            g.drawText (name, l.withTrimmedLeft (16), juce::Justification::centredLeft);
            g.setFont (fonts::mono (11.5f));
            g.setColour (textMuted);
            g.drawText (value, l, juce::Justification::centredRight);
        };
        line (TR ("Battery"), batteryText, ! onBattery);
        line (TR ("Devices reconnect"), TR ("automatic"), true);
        line (TR ("Stage mode lock"), TR ("hold L"), true);
    }

    // ==========================================================================================
    // Phone remote

    void QrView::setText (const juce::String& t)
    {
        if (t == text) return;
        text = t;
        modules.clear();
        if (text.isNotEmpty())
        {
            try
            {
                const auto qr = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
                const int n = qr.getSize();
                modules.assign ((size_t) n, std::vector<bool> ((size_t) n, false));
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x)
                        modules[(size_t) y][(size_t) x] = qr.getModule (x, y);
            }
            catch (...) { modules.clear(); }
        }
        repaint();
    }

    void QrView::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        const float side = juce::jmin (r.getWidth(), r.getHeight());
        auto card = r.withSizeKeepingCentre (side, side);
        if (modules.empty())
        {
            g.setColour (inset);
            g.fillRoundedRectangle (card, 5.0f);
            g.setColour (border);
            g.drawRoundedRectangle (card.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (textOff);
            g.setFont (fonts::ui (11.0f));
            g.drawFittedText (TR ("QR code appears when the remote is on"), card.reduced (8).toNearestInt(), juce::Justification::centred, 3);
            return;
        }
        g.setColour (juce::Colour (0xffe9ecef));
        g.fillRoundedRectangle (card, 5.0f);
        const int n = (int) modules.size();
        const float quiet = 2.0f;                       // quiet zone in modules
        const float m = side / ((float) n + 2.0f * quiet);
        g.setColour (juce::Colour (0xff0a0b0c));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (modules[(size_t) y][(size_t) x])
                    g.fillRect (juce::Rectangle<float> (card.getX() + (quiet + (float) x) * m, card.getY() + (quiet + (float) y) * m, m + 0.35f, m + 0.35f));
    }

    PhonePanel::PhonePanel (AppCore& c) : core (c)
    {
        styleToggle (toggle, TR ("Phone remote"));
        toggle.setTooltip (TR ("Control BR41NROD from your phone: same Wi-Fi, scan the code, done. Nothing to install."));
        toggle.onClick = [this] { core.setPhoneRemote (toggle.getToggleState()); refresh(); };
        addAndMakeVisible (toggle);
        qr.setTooltip (TR ("Click for a bigger code"));
        qr.onClick = [this] { if (core.isPhoneRemoteOn()) showBigQr(); };
        addAndMakeVisible (qr);
        bigQr.onClick = [this] { showBigQr(); };
        addChildComponent (bigQr);
        refresh();
    }

    void PhonePanel::refresh()
    {
        toggle.setToggleState (core.isPhoneRemoteOn(), juce::dontSendNotification);
        shownUrl = core.remote.url();
        qr.setText (shownUrl);
        qr.setVisible (getHeight() >= fullHeight);
        bigQr.setVisible (getHeight() < fullHeight && shownUrl.isNotEmpty());
        repaint();
    }

    void PhonePanel::resized()
    {
        auto r = getLocalBounds().reduced (14);
        r.removeFromTop (24);
        if (getHeight() >= fullHeight)
        {
            qr.setBounds (r.removeFromLeft (r.getHeight()));
            r.removeFromLeft (12);
            toggle.setBounds (r.removeFromTop (30));
        }
        else
        {
            toggle.setBounds (r.removeFromLeft (r.getWidth() / 2 - 4).withHeight (30));
            r.removeFromLeft (8);
            bigQr.setBounds (r.withHeight (30));
        }
        qr.setVisible (getHeight() >= fullHeight);
        bigQr.setVisible (getHeight() < fullHeight && shownUrl.isNotEmpty());
    }

    void PhonePanel::paint (juce::Graphics& g)
    {
        drawPanel (g, getLocalBounds().toFloat());
        drawLabel (g, TR ("Phone remote · same Wi-Fi"), getLocalBounds().reduced (14).removeFromTop (18));

        const bool on = core.isPhoneRemoteOn();
        const int phones = on ? core.remote.connectedPhones() : 0;
        const bool full = getHeight() >= fullHeight;
        if (! full && bigQr.isVisible())
        {
            drawLed (g, { (float) getWidth() - 22.0f, 21.0f }, 7.0f, good, phones > 0);
            return;
        }
        auto t = full ? getLocalBounds().reduced (14).withTrimmedTop (24 + 30 + 8).withTrimmedLeft (qr.getRight() - 2)
                      : getLocalBounds().reduced (14).withTrimmedTop (24).withTrimmedLeft (toggle.getRight() - 2);

        g.setFont (fonts::ui (12.0f));
        if (! on)
        {
            g.setColour (textMuted);
            g.drawFittedText (full ? TR ("Turn on, then scan the code with your phone camera: next song, start/stop, tap, panic.")
                                   : TR ("Big buttons on your phone"),
                              t, juce::Justification::topLeft, full ? 5 : 2);
            return;
        }
        if (shownUrl.isEmpty())
        {
            g.setColour (warn);
            g.drawFittedText (TR ("Not on a network. Join a Wi-Fi or your phone's hotspot."), t, juce::Justification::topLeft, 4);
            return;
        }
        drawLed (g, { (float) t.getX() + 4.0f, (float) t.getY() + 8.0f }, 7.0f, good, phones > 0);
        g.setColour (phones > 0 ? goodSoft : textMuted);
        g.drawText (phones > 0 ? TRN (phones, "{0} phone connected", "{0} phones connected") : TR ("Waiting for a phone"),
                    t.removeFromTop (16).withTrimmedLeft (14), juce::Justification::centredLeft, true);
        if (! full) return;
        t.removeFromTop (6);
        g.setColour (label);
        g.setFont (fonts::mono (10.5f));
        g.drawFittedText (shownUrl.fromFirstOccurrenceOf ("//", false, false).upToFirstOccurrenceOf ("/", false, false),
                          t.removeFromTop (16), juce::Justification::centredLeft, 1);
        g.setFont (fonts::ui (11.0f));
        g.setColour (textOff);
        g.drawFittedText (TR ("Firewall asks once: allow on private networks."), t.removeFromTop (30), juce::Justification::topLeft, 2);
    }

    void PhonePanel::showBigQr()
    {
        struct Big : juce::Component
        {
            explicit Big (const juce::String& url) : link (url)
            {
                qr.setText (url);
                addAndMakeVisible (qr);
                setSize (360, 420);
            }
            void resized() override { qr.setBounds (getLocalBounds().reduced (20).withTrimmedBottom (60)); }
            void paint (juce::Graphics& g) override
            {
                g.fillAll (panel);
                auto b = getLocalBounds().reduced (20).removeFromBottom (54);
                g.setColour (text);
                g.setFont (fonts::ui (14.0f, true));
                g.drawText (TR ("Scan with your phone camera"), b.removeFromTop (22), juce::Justification::centred);
                g.setColour (label);
                g.setFont (fonts::mono (11.0f));
                g.drawText (link, b, juce::Justification::centred, true);
            }
            QrView qr;
            juce::String link;
        };
        // Shown inside the main window (not as its own desktop window): no dark corners anywhere.
        auto* top = getTopLevelComponent();
        auto& src = qr.isVisible() ? static_cast<juce::Component&> (qr) : static_cast<juce::Component&> (bigQr);
        const auto target = top->getLocalArea (&src, src.getLocalBounds());
        bigBox = &juce::CallOutBox::launchAsynchronously (std::make_unique<Big> (shownUrl), target, top);
    }
}
