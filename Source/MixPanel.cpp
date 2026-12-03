#include "MixPanel.h"

namespace thoreau
{

using namespace Pequod;

namespace
{
    constexpr int overheads = -1, room = -2, master = -3;
}

MixPanel::MixPanel (DrumEngine& e) : engine (e)
{
    auto make = [this] (int track)
    {
        auto s = std::make_unique<Strip>();
        s->track = track;
        auto* sp = s.get();
        auto& f = s->fader;
        f.setRange (-60.0, 6.0, 0.1);
        f.setSkewFactorFromMidPoint (-12.0);
        f.setDoubleClickReturnValue (true, 0.0);
        f.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
        f.setColour (juce::Slider::textBoxTextColourId, Pequod::Colours::textDim);
        f.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        f.textFromValueFunction = [] (double v) { return v <= -59.9 ? juce::String ("-inf") : juce::String (v, 1); };
        f.onValueChange = [this, sp]
        {
            const float v = (float) sp->fader.getValue();
            auto& p = engine.project;
            if (sp->track >= 0) p.tracks[(size_t) sp->track].levelDb = v;
            else if (sp->track == overheads) p.ohDb = v;
            else if (sp->track == room) p.roomDb = v;
            else { p.masterDb = v; if (onMasterChanged) onMasterChanged(); }
            p.changed();
        };
        f.onDragEnd = [this] { if (onEdited) onEdited(); };
        addAndMakeVisible (f);

        if (track >= 0)
        {
            auto& pn = s->pan;
            pn.setRange (-1.0, 1.0, 0.01);
            pn.setDoubleClickReturnValue (true, 0.0);
            pn.setTooltip ("Pan, in the mix (double-click: centre)");
            pn.onValueChange = [this, sp] { engine.project.tracks[(size_t) sp->track].pan = (float) sp->pan.getValue(); engine.project.changed(); };
            pn.onDragEnd = [this] { if (onEdited) onEdited(); };
            addAndMakeVisible (pn);
        }
        if (track != master)
        {
            for (auto* b : { &s->mute, &s->solo })
            {
                b->setClickingTogglesState (true);
                if (track >= 0 || b == &s->mute) addAndMakeVisible (b);
            }
            s->mute.setColour (juce::TextButton::buttonOnColourId, Pequod::Colours::danger);
            s->mute.setTooltip ("Mute, in the mix only");
            s->solo.setTooltip ("Solo, in the mix only");
            s->mute.onClick = [this, sp]
            {
                auto& p = engine.project;
                const bool on = sp->mute.getToggleState();
                if (sp->track >= 0) p.tracks[(size_t) sp->track].mixMute = on;
                else if (sp->track == overheads) p.ohMute = on;
                else p.roomMute = on;
                p.changed();
                if (onEdited) onEdited();
            };
            s->solo.onClick = [this, sp]
            {
                engine.project.tracks[(size_t) sp->track].mixSolo = sp->solo.getToggleState();
                engine.project.changed();
                if (onEdited) onEdited();
            };
        }
        strips.push_back (std::move (s));
    };
    for (int t = 0; t < kTracks; ++t) make (t);
    make (overheads);
    make (room);
    make (master);
    refresh();
    startTimerHz (30);
}

bool MixPanel::hasMics() const { return KitBus::hasMics (engine.project.kit.load()); }

juce::String MixPanel::nameOf (const Strip& s) const
{
    if (s.track >= 0) return engine.project.padName (s.track);
    return s.track == overheads ? "OVERHEADS" : s.track == room ? "ROOM" : "MIX";
}

void MixPanel::refresh()
{
    const auto& p = engine.project;
    for (auto& s : strips)
    {
        double v = 0.0;
        if (s->track >= 0)
        {
            const auto& tr = p.tracks[(size_t) s->track];
            v = tr.levelDb.load();
            s->pan.setValue (tr.pan.load(), juce::dontSendNotification);
            s->mute.setToggleState (tr.mixMute.load(), juce::dontSendNotification);
            s->solo.setToggleState (tr.mixSolo.load(), juce::dontSendNotification);
            s->fader.setDoubleClickReturnValue (true, (double) p.slotFor (s->track).levelDb);
        }
        else if (s->track == overheads) { v = p.ohDb.load(); s->mute.setToggleState (p.ohMute.load(), juce::dontSendNotification); s->fader.setDoubleClickReturnValue (true, (double) kitAt (p.kit).ohDb); }
        else if (s->track == room)      { v = p.roomDb.load(); s->mute.setToggleState (p.roomMute.load(), juce::dontSendNotification); s->fader.setDoubleClickReturnValue (true, (double) kitAt (p.kit).roomDb); }
        else v = p.masterDb.load();
        s->fader.setValue (v, juce::dontSendNotification);
        s->fader.updateText();
    }
    if (showMics != hasMics()) { showMics = hasMics(); resized(); }
    repaint();
}

void MixPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 12);
    titleArea = r.removeFromTop (26);
    r.removeFromTop (6);
    // the drums, then (a gap) the overheads and room, then (a gap) the master
    const int n = kTracks + (showMics ? 2 : 0) + 1;
    const int gaps = showMics ? 2 : 1;
    const int w = juce::jmin (78, (r.getWidth() - gaps * 18) / n);
    int x = r.getX();
    for (auto& s : strips)
    {
        const bool mic = s->track == overheads || s->track == room;
        for (auto* c : { (juce::Component*) &s->fader, (juce::Component*) &s->mute })
            c->setVisible (! mic || showMics);
        if (s->track == master) s->mute.setVisible (false);
        if (mic && ! showMics) { s->area = {}; continue; }
        if (s->track == overheads || s->track == master) x += 18;
        s->area = { x, r.getY(), w, r.getHeight() };
        x += w;
        auto a = s->area.reduced (3, 0);
        s->nameArea = a.removeFromTop (34);
        auto top = a.removeFromTop (44);
        if (s->track >= 0) s->pan.setBounds (top.withSizeKeepingCentre (38, 38));
        auto bs = a.removeFromTop (24);
        if (s->track >= 0)
        {
            s->mute.setBounds (bs.removeFromLeft (bs.getWidth() / 2).reduced (1, 0));
            s->solo.setBounds (bs.reduced (1, 0));
        }
        else s->mute.setBounds (bs.withSizeKeepingCentre (juce::jmin (bs.getWidth(), 34), bs.getHeight()));
        a.removeFromTop (6);
        s->meter = a.removeFromRight (8).withTrimmedBottom (20).reduced (0, 6);
        s->fader.setBounds (a);
    }
}

void MixPanel::timerCallback()
{
    for (auto& s : strips)
    {
        float pk = 0.0f;
        if (s->track >= 0) pk = engine.popMixPeak (s->track);
        else if (s->track == overheads) pk = engine.popOverheadsPeak() * (engine.project.ohMute.load() ? 0.0f : juce::Decibels::decibelsToGain (engine.project.ohDb.load()));
        else if (s->track == room) pk = engine.popRoomPeak() * (engine.project.roomMute.load() ? 0.0f : juce::Decibels::decibelsToGain (engine.project.roomDb.load()));
        else pk = juce::jmax (engine.popMasterPeak (0), engine.popMasterPeak (1));
        s->level = juce::jmax (pk, s->level * 0.86f);
    }
    if (isShowing()) repaint();
}

void MixPanel::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);
    g.setColour (Pequod::Colours::mustard);
    g.setFont (heading (16.0f));
    g.drawText ("MIX", titleArea.withWidth (60), juce::Justification::centredLeft);
    g.setColour (Pequod::Colours::textDim);
    g.setFont (body (11.5f));
    g.drawText ("The mix out only: each drum's own output (and the overheads and room) stay as they are, for the desk.",
                titleArea.withTrimmedLeft (60), juce::Justification::centredLeft);

    for (auto& s : strips)
    {
        if (s->area.isEmpty()) continue;
        auto a = s->area.reduced (2, 0).toFloat();
        g.setColour (s->track == master ? Pequod::Colours::panelHi.brighter (0.06f) : Pequod::Colours::panelHi.withAlpha (0.55f));
        g.fillRoundedRectangle (a, 4.0f);
        g.setColour (s->track == master ? Pequod::Colours::mustard : Pequod::Colours::text);
        g.setFont (heading (10.5f));
        g.drawFittedText (nameOf (*s), s->nameArea.reduced (2, 2), juce::Justification::centred, 2, 0.75f);
        // the meter
        auto m = s->meter.toFloat();
        g.setColour (Pequod::Colours::well);
        g.fillRoundedRectangle (m, 2.0f);
        const float db = juce::Decibels::gainToDecibels (s->level, -60.0f);
        const float h = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f) * m.getHeight();
        juce::ColourGradient gr (Pequod::Colours::mustard, 0.0f, m.getBottom(), Pequod::Colours::danger, 0.0f, m.getY(), false);
        gr.addColour (0.8, Pequod::Colours::mustard.brighter (0.4f));
        g.setGradientFill (gr);
        g.fillRect (m.withTop (m.getBottom() - h));
    }
}

} // namespace thoreau
