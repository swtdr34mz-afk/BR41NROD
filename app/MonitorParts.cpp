#include "MonitorPage.h"

namespace swtd::br41nrod
{
    using namespace swtd::colours;


    juce::Colour colourFor (const Description& d)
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

                juce::String state = ! p.online ? TR ("offline") : (! p.enabled ? TR ("off") : (p.error.isNotEmpty() ? TR ("error") : juce::String()));
                g.setFont (fonts::mono (11.0f));
                g.setColour (label);
                if (state.isNotEmpty())
                    g.drawText (state, r.removeFromRight (64), juce::Justification::centredRight);

                g.setFont (fonts::ui (13.0f, p.open));
                g.setColour (p.open ? text : textOff);
                g.drawText (p.name, r, juce::Justification::centredLeft, true);

                juce::String tip = p.name + " " + (p.isInput ? TR ("(input)") : TR ("(output)"));
                if (p.error.isNotEmpty()) tip << "\n" << p.error;
                else if (! p.online) tip << "\n" << TR ("Not connected – reconnects automatically");
                tip << "\n" << (p.enabled ? TR ("Click to switch off") : TR ("Click to switch on"));
                if (p.online) hits.push_back ({ row, p.index, p.enabled, tip });
            }
            if (! any)
            {
                g.setFont (fonts::ui (12.0f));
                g.setColour (textOff);
                g.drawText (inputs ? TR ("No inputs found") : TR ("No outputs found"), area.removeFromTop (28), juce::Justification::centredLeft);
            }
            area.removeFromTop (18);
        };

        section (TR ("Inputs"), true);
        section (TR ("Outputs"), false);

        auto hint = getLocalBounds().reduced (12).removeFromBottom (54);
        g.setColour (borderHi);
        g.drawRoundedRectangle (hint.toFloat(), 4.0f, 1.0f);
        g.setColour (label);
        g.setFont (fonts::ui (11.5f));
        g.drawFittedText (TR ("Plug devices in or out at any time – ports appear and reconnect on their own."),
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
        drawLabel (g, TR ("Selected message"), r.removeFromTop (16));

        if (! hasEvent)
        {
            g.setColour (textOff);
            g.setFont (fonts::ui (13.0f));
            g.drawFittedText (TR ("Click a message in the log to see it in detail."), r.removeFromTop (60),
                              juce::Justification::topLeft, 3);
            return;
        }

        r.removeFromTop (6);
        g.setColour (text);
        g.setFont (fonts::ui (21.0f, true));
        g.drawText (juce::String (desc.typeName) + (event.direction == Direction::out ? "  " + TR ("(sent)") : juce::String()),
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
        cell (top.removeFromLeft (half - 1), TR ("Channel"), desc.channel > 0 ? juce::String (desc.channel) : juce::String (juce::String::fromUTF8 ("—")));
        top.removeFromLeft (1);
        cell (top, TR ("Size"), TRN ((int) event.size, "{0} byte", "{0} bytes"));
        cell (bottom.removeFromLeft (half - 1), TR ("Value"), desc.data.empty() ? juce::String (juce::String::fromUTF8 ("—")) : juce::String (desc.data));
        bottom.removeFromLeft (1);
        cell (bottom, TR ("Raw"), juce::String (toHex (event.bytes.data(), juce::jmin (event.storedSize(), 3))) + (event.size > 3 ? juce::String::fromUTF8 (" …") : ""));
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
            drawLabel (g, TR ("SysEx check"), r.removeFromTop (16));
            g.setFont (fonts::ui (13.0f));
            g.setColour (sysexProblem.isEmpty() ? goodSoft : warn);
            g.drawText (sysexProblem.isEmpty() ? TR ("Structure looks valid") : sysexProblem,
                        r.removeFromTop (20), juce::Justification::centredLeft);
            r.removeFromTop (8);
            drawLabel (g, TR ("Bytes"), r.removeFromTop (16));
            g.setColour (text);
            g.setFont (fonts::mono (11.5f));
            g.drawFittedText (juce::String (toHex (event.bytes.data(), event.storedSize(), 64)) + (event.truncated ? juce::String::fromUTF8 (" … ") + TR ("(truncated)") : juce::String()),
                              r.removeFromTop (100), juce::Justification::topLeft, 7);
        }
    }

}
