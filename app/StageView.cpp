#include "StageView.h"

#include "Platform.h"

namespace swtd::br41nrod
{
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    static juce::Font stageFont (float h, bool bold = true)
    {
        return swtd::fonts::ui (h, bold);
    }

    void BigButton::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto red = StageView::red;
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        if (solid)
        {
            g.setColour ((pressed ? red.darker (0.3f) : red).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (juce::Colours::black);
        }
        else
        {
            g.setColour ((emphasis ? juce::Colour (0xff2a0a08) : juce::Colours::black).brighter (pressed ? 0.15f : 0.0f));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour ((emphasis ? red : StageView::line.brighter (0.3f)).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);
            g.setColour (red.withMultipliedAlpha (alpha));
        }
        g.setFont (stageFont (juce::jlimit (13.0f, 28.0f, juce::jmin ((float) getHeight() * 0.32f, (float) getWidth() / (float) juce::jmax (6, text.length()) * 0.95f))).withExtraKerningFactor (0.12f));
        g.drawText (text, getLocalBounds(), juce::Justification::centred);
    }

    StageView::StageView (AppCore& c) : core (c)
    {
        prev.onClick  = [this] { core.previousSong(); };
        next.onClick  = [this] { core.nextSong(); };
        stop.onClick  = [this] { core.stopAll(); };
        start.onClick = [this] { core.startStop(); };
        panic.onClick = [this] { core.panic(); };
        leave.onClick = [this] { if (! locked && onLeave) onLeave(); };
        for (auto* b : { &prev, &next, &stop, &start, &panic, &leave }) addAndMakeVisible (b);
        setLocked (true);
        startTimerHz (30);
    }

    void StageView::setLocked (bool l)
    {
        locked = l;
        for (auto* b : { &prev, &next, &stop, &start, &leave }) b->setEnabled (! l);   // Panic always works
        repaint();
    }

    void StageView::timerCallback()
    {
        if (! isShowing()) return;
        const bool down = juce::KeyPress::isKeyCurrentlyDown ('L') || juce::KeyPress::isKeyCurrentlyDown ('l');
        if (down && ! lWasDown) lHeldSince = nowMs();
        if (down && lHeldSince > 0 && nowMs() - lHeldSince > 2000.0) { setLocked (! locked); lHeldSince = 0; }
        lWasDown = down;
        const bool alert = ! core.lostDevices().empty();
        if (alert == alertArea.isEmpty()) resized();
        if (--batteryCountdown <= 0)
        {
            batteryCountdown = 300;
            const auto b = platform::getBattery();
            batteryText = b.available ? TRF ("Battery {0} %", b.percent) + (b.onPower ? " " + TR ("plugged") : juce::String()) : juce::String();
           #if BR41NROD_SELFTEST
            if (core.demo) batteryText = TRF ("Battery {0} %", 87) + " " + TR ("plugged");
           #endif
        }
        start.text = core.engine.isTransportRunning() ? TR ("❚❚ RUNNING") : TR ("▶ START");
        repaint();
    }

    void StageView::resized()
    {
        auto r = getLocalBounds().reduced (28, 20);
        topBar = r.removeFromTop (34);
        leave.setBounds (topBar.removeFromRight (120).reduced (0, 2));
        r.removeFromTop (16);
        const bool alert = ! core.lostDevices().empty();
        alertArea = alert ? r.removeFromTop (64) : juce::Rectangle<int>();
        if (alert) r.removeFromTop (20);

        auto buttons = r.removeFromBottom (92);
        r.removeFromBottom (20);
        const int unit = (buttons.getWidth() - 4 * 14) / 6;
        prev.setBounds (buttons.removeFromLeft (unit)); buttons.removeFromLeft (14);
        next.setBounds (buttons.removeFromLeft (unit * 2)); buttons.removeFromLeft (14);
        start.setBounds (buttons.removeFromLeft (unit)); buttons.removeFromLeft (14);
        stop.setBounds (buttons.removeFromLeft (unit)); buttons.removeFromLeft (14);
        panic.setBounds (buttons);

        auto right = r.removeFromRight (juce::jmax (320, r.getWidth() / 3));
        r.removeFromRight (20);
        songArea = r;
        nextArea = right.removeFromTop (juce::jmin (210, right.getHeight() / 2));
        right.removeFromTop (20);
        rigArea = right;
    }

    void StageView::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black);
        const auto now = juce::Time::getCurrentTime();

        // top bar
        auto t = topBar;
        g.setColour (red);
        g.setFont (stageFont (15.0f).withExtraKerningFactor (0.2f));
        g.drawText (locked ? TR ("STAGE  ·  LOCKED") : TR ("STAGE  ·  UNLOCKED"),
                    t.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), locked ? TR ("STAGE  ·  LOCKED") : TR ("STAGE  ·  UNLOCKED")) + 36), juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (stageFont (14.0f, false));
        g.drawText (locked ? TR ("Hold L for 2 s to unlock") : TR ("Hold L for 2 s to lock"), t.removeFromLeft (300), juce::Justification::centredLeft);
        juce::String status;
        if (core.recorder.isTaking()) status << juce::String::fromUTF8 ("● REC    ");
        if (core.isPhoneRemoteOn() && core.remote.connectedPhones() > 0) status << TR ("Phone") << "    ";
        status << now.formatted ("%H:%M");
        if (batteryText.isNotEmpty()) status << "    " << batteryText;
        status << "    " << (core.session.keepAwake ? TR ("Awake ✓") : TR ("Sleep allowed"));
        g.setFont (swtd::fonts::mono (14.0f));
        g.drawText (status, t.withTrimmedRight (20), juce::Justification::centredRight);

        // device lost
        const auto lost = core.lostDevices();
        if (! lost.empty() && ! alertArea.isEmpty())
        {
            g.setColour (red);
            g.fillRoundedRectangle (alertArea.toFloat(), 6.0f);
            g.setColour (juce::Colours::black);
            auto a = alertArea.reduced (22, 0);
            g.setFont (stageFont (24.0f).withExtraKerningFactor (0.05f));
            juce::String names;
            for (auto& n : lost) names << (names.isEmpty() ? "" : ", ") << n;
            g.drawText (TRF ("{0} LOST", swtd::upper (names)), a.removeFromLeft (a.getWidth() / 2), juce::Justification::centredLeft, true);
            g.setFont (stageFont (16.0f, false));
            g.drawText (TR ("Disconnected · reconnects by itself · clock keeps running for the others"), a, juce::Justification::centredRight, true);
        }

        // current song
        g.setColour (line);
        g.drawRoundedRectangle (songArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
        auto s = songArea.reduced (28, 24);
        g.setColour (dim);
        g.setFont (stageFont (14.0f).withExtraKerningFactor (0.2f));
        g.drawText (TR ("SONG") + " " + juce::String (core.session.currentSong + 1).paddedLeft ('0', 2) + " / "
                    + juce::String ((int) core.session.songs.size()).paddedLeft ('0', 2), s.removeFromTop (20), juce::Justification::centredLeft);
        g.setColour (red);
        g.setFont (stageFont (juce::jmin (84.0f, (float) s.getHeight() * 0.3f)));
        g.drawFittedText (swtd::upper (core.session.song().name), s.removeFromTop ((int) juce::jmin (100.0f, (float) s.getHeight() * 0.36f)),
                          juce::Justification::centredLeft, 1, 0.6f);
        s.removeFromTop (10);

        g.setColour (dim);
        g.setFont (stageFont (14.0f).withExtraKerningFactor (0.2f));
        g.drawText (TR ("BPM"), s.removeFromTop (18), juce::Justification::centredLeft);
        auto bpmRow = s.removeFromTop (juce::jmin (150, s.getHeight()));
        g.setColour (red);
        const float bpmSize = juce::jmin (130.0f, (float) bpmRow.getHeight() * 0.9f);
        g.setFont (swtd::fonts::mono (bpmSize));
        auto bpmText = bpmRow.removeFromLeft ((int) (bpmSize * 3.1f));
        g.drawText (juce::String (core.engine.getTempo(), 1), bpmText, juce::Justification::centredLeft);

        const auto ticks = core.engine.ticksSinceStart();
        const auto bb = barBeatFromTicks (ticks);
        auto beatCol = bpmRow.withTrimmedLeft (24);
        auto beats = beatCol.withHeight (44).withY (bpmRow.getCentreY() - 34);
        for (int i = 1; i <= 4; ++i)
        {
            auto cell = beats.removeFromLeft (44).toFloat();
            beats.removeFromLeft (12);
            if (ticks >= 0 && bb.beat == i) { g.setColour (red); g.fillRoundedRectangle (cell, 5.0f); }
            else { g.setColour (juce::Colour (0xff4a1512)); g.drawRoundedRectangle (cell.reduced (1.0f), 5.0f, 2.0f); }
        }
        g.setColour (dim);
        g.setFont (swtd::fonts::mono (22.0f));
        g.drawText (ticks >= 0 ? TRF ("Bar {0}", (int) bb.bar) + "  4/4" : TR ("stopped"),
                    beatCol.withY (bpmRow.getCentreY() + 18).withHeight (30), juce::Justification::centredLeft);

        // next song
        g.setColour (line);
        g.drawRoundedRectangle (nextArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
        auto n = nextArea.reduced (24, 20);
        g.setColour (dim);
        g.setFont (stageFont (14.0f).withExtraKerningFactor (0.2f));
        g.drawText (TR ("NEXT"), n.removeFromTop (20), juce::Justification::centredLeft);
        const int ni = core.session.currentSong + 1;
        g.setColour (red);
        if (ni < (int) core.session.songs.size())
        {
            const auto& ns = core.session.songs[(size_t) ni];
            g.setFont (stageFont (38.0f));
            g.drawFittedText (swtd::upper (ns.name), n.removeFromTop (48), juce::Justification::centredLeft, 1, 0.6f);
            g.setColour (dim);
            g.setFont (swtd::fonts::mono (17.0f));
            g.drawText (juce::String (ns.bpm, 1) + " " + TR ("BPM") + juce::String::fromUTF8 (" · ") + TRN ((int) ns.programs.size(), "{0} program", "{0} programs")
                        + juce::String::fromUTF8 (" · ") + TRN ((int) ns.zones.size(), "{0} zone", "{0} zones"),
                        n.removeFromTop (26), juce::Justification::centredLeft);
        }
        else
        {
            g.setFont (stageFont (30.0f));
            g.drawText (TR ("END OF SET"), n.removeFromTop (48), juce::Justification::centredLeft);
        }
        g.setColour (dim);
        g.setFont (stageFont (15.0f, false));
        g.drawText (TR ("Footswitch, Space or → "), n.removeFromTop (24), juce::Justification::centredLeft);

        // rig
        g.setColour (line);
        g.drawRoundedRectangle (rigArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
        auto rr = rigArea.reduced (24, 18);
        g.setColour (dim);
        g.setFont (stageFont (14.0f).withExtraKerningFactor (0.2f));
        g.drawText (TR ("RIG"), rr.removeFromTop (22), juce::Justification::centredLeft);
        const auto rigNames = core.outputNames();
        for (const auto& name : rigNames)
        {
            if (rr.getHeight() < 30) break;
            const auto* dev = core.session.findDevice (name);
            const bool muted = dev != nullptr && dev->muted;
            auto row = rr.removeFromTop (40);
            g.setColour (dark);
            g.fillRect (row.removeFromTop (1));
            const bool ok = core.isOutputOnline (name);
            auto dot = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ (float) row.getX() + 7.0f, (float) row.getCentreY() });
            g.setColour (red);
            if (ok) g.fillEllipse (dot); else g.drawEllipse (dot.reduced (1.0f), 2.0f);
            g.setColour (ok ? red : juce::Colour (0xffff8a80));
            g.setFont (stageFont (19.0f, false));
            g.drawText (name, row.withTrimmedLeft (28), juce::Justification::centredLeft, true);
            g.setFont (swtd::fonts::mono (16.0f, true));
            g.drawText (! ok ? TR ("OFFLINE") : (muted ? TR ("MUTED") : TR ("OK")), row, juce::Justification::centredRight);
        }
        if (rigNames.isEmpty())
        {
            g.setColour (dim);
            g.setFont (stageFont (15.0f, false));
            g.drawFittedText (TR ("No MIDI outputs found. Connect your synths by USB or a MIDI interface."), rr.removeFromTop (60), juce::Justification::topLeft, 2);
        }
    }
}
