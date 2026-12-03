#include "PadPanel.h"
#include "Melville.h"

namespace thoreau
{

using namespace Pequod;

namespace
{
    void styleKnob (juce::Slider& s)
    {
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 15);
        s.setColour (juce::Slider::textBoxTextColourId, Pequod::Colours::textDim);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
}

//==============================================================================
PadPanel::PadPanel (DrumEngine& e) : engine (e)
{
    learnButton.setClickingTogglesState (true);
    learnButton.setTooltip ("Learn: hit the e-kit pad (or key) that should play this drum. A drum can have several (head and rim, bow and edge)");
    learnButton.onClick = [this] { if (learnButton.getToggleState()) learn (track); else engine.learnPad (-1); };
    clearButton.setTooltip ("Forget this drum's e-kit notes (its kit's own note still plays it)");
    clearButton.onClick = [this] { clearNotes (track); };
    onlyButton.setClickingTogglesState (true);
    onlyButton.setTooltip ("Only the e-kit notes play the drums: the kits' own (General MIDI) notes don't. For e-kits whose notes clash with the kit's");
    onlyButton.onClick = [this] { engine.project.pads.padsOnly = onlyButton.getToggleState(); refresh(); if (onEdited) onEdited(); };
    for (auto* b : { &learnButton, &clearButton, &onlyButton }) addAndMakeVisible (b);

    curveKnob.setRange (-1.0, 1.0, 0.01);
    curveKnob.setDoubleClickReturnValue (true, 0.0);
    curveKnob.textFromValueFunction = [] (double v) { return std::abs (v) < 0.02 ? juce::String ("AS PLAYED") : v < 0 ? "SOFT " + juce::String (juce::roundToInt (-v * 100)) : "HARD " + juce::String (juce::roundToInt (v * 100)); };
    curveKnob.setTooltip ("Velocity curve: SOFT brings light hits up, HARD makes it take a real hit to sound loud");
    curveKnob.onValueChange = [this] { engine.project.pads.pads[(size_t) track].curve = (float) curveKnob.getValue(); repaint (curveArea); };
    curveKnob.onDragEnd = [this] { if (onEdited) onEdited(); };
    floorKnob.setRange (0.0, 0.9, 0.01);
    floorKnob.setDoubleClickReturnValue (true, 0.0);
    floorKnob.textFromValueFunction = [] (double v) { return v < 0.005 ? juce::String ("OFF") : juce::String (juce::roundToInt (v * 100)) + " %"; };
    floorKnob.setTooltip ("The quietest it plays: ghost notes from a pad that barely registers still sound");
    floorKnob.onValueChange = [this] { engine.project.pads.pads[(size_t) track].floor = (float) floorKnob.getValue(); repaint (curveArea); };
    floorKnob.onDragEnd = [this] { if (onEdited) onEdited(); };
    for (auto* s : { &curveKnob, &floorKnob }) { styleKnob (*s); addAndMakeVisible (s); }

    mapBox.setTextWhenNothingSelected ("Map an e-kit...");
    mapBox.addItem (ekitMapName (EkitMap::generalMidi), 1);
    mapBox.addItem (ekitMapName (EkitMap::roland), 2);
    mapBox.addSeparator();
    mapBox.addItem ("Forget every pad's e-kit notes", 3);
    mapBox.setTooltip ("Give every drum the notes a typical e-kit sends (head, rim, edge, bell and pedal). Learn any that differ");
    mapBox.onChange = [this]
    {
        const int id = mapBox.getSelectedId();
        mapBox.setSelectedId (0, juce::dontSendNotification);
        if (id == 1 || id == 2) applyEkitMap (engine.project, id == 2 ? EkitMap::roland : EkitMap::generalMidi);
        else if (id == 3) for (auto& p : engine.project.pads.pads) p.clearNotes();
        else return;
        if (onMessage) onMessage (id == 3 ? "e-kit notes forgotten" : "e-kit mapped: " + ekitMapName (id == 2 ? EkitMap::roland : EkitMap::generalMidi));
        refresh();
        if (onEdited) onEdited();
    };
    addAndMakeVisible (mapBox);

    hatBox.addItem ("No pedal", 1);
    for (int cc : { 4, 1, 2, 11, 64 }) hatBox.addItem ("CC " + juce::String (cc) + (cc == 4 ? "  (most e-kits)" : ""), 100 + cc);
    hatBox.setTooltip ("The controller your hi-hat pedal sends: it opens and closes the hats (and chokes them when you shut it)");
    hatBox.onChange = [this]
    {
        const int id = hatBox.getSelectedId();
        engine.project.pads.hatCC = id == 1 ? -1 : id - 100;
        if (onEdited) onEdited();
    };
    addAndMakeVisible (hatBox);

    refresh();
    startTimerHz (20);
}

void PadPanel::setTrack (int t)
{
    track = juce::jlimit (0, kTracks - 1, t);
    refresh();
}

void PadPanel::refresh()
{
    const auto& pad = engine.project.pads.pads[(size_t) track];
    curveKnob.setValue (pad.curve.load(), juce::dontSendNotification);
    floorKnob.setValue (pad.floor.load(), juce::dontSendNotification);
    curveKnob.updateText(); floorKnob.updateText();
    onlyButton.setToggleState (engine.project.pads.padsOnly.load(), juce::dontSendNotification);
    const int cc = engine.project.pads.hatCC.load();
    hatBox.setSelectedId (cc < 0 ? 1 : 100 + cc, juce::dontSendNotification);
    if (hatBox.getSelectedId() == 0) { hatBox.addItem ("CC " + juce::String (cc), 100 + cc); hatBox.setSelectedId (100 + cc, juce::dontSendNotification); }
    learnButton.setToggleState (engine.getLearningPad() == track, juce::dontSendNotification);
    repaint();
}

void PadPanel::learn (int t)
{
    track = t;
    engine.learnPad (t);
    refresh();
    if (onMessage) onMessage ("learning " + engine.project.padName (t) + ": hit the pad that should play it");
}

void PadPanel::clearNotes (int t)
{
    engine.project.pads.pads[(size_t) t].clearNotes();
    if (engine.getLearningPad() == t) engine.learnPad (-1);
    refresh();
    if (onEdited) onEdited();
}

void PadPanel::timerCallback()
{
    const int l = engine.getLearningPad();
    if (l != shownLearning)
    {
        // a learn finished: its note is in
        if (shownLearning >= 0 && l < 0 && engine.getLearntNote() >= 0)
        {
            if (onMessage) onMessage (engine.project.padName (shownLearning) + " learnt " + juce::MidiMessage::getMidiNoteName (engine.getLearntNote(), true, true, 3)
                                      + " (" + juce::String (engine.getLearntNote()) + ")");
            if (onEdited) onEdited();
        }
        shownLearning = l;
        refresh();
    }
    const float o = engine.hasHatPedal() ? engine.getHatOpenness() : -1.0f;
    if (o != shownOpen) { shownOpen = o; repaint (hatMeter.expanded (2)); }
}

void PadPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 12);
    titleArea = r.removeFromTop (42);
    notesArea = r.removeFromTop (58);
    {
        auto b = r.removeFromTop (30);
        learnButton.setBounds (b.removeFromLeft (b.getWidth() / 2).reduced (2, 2));
        clearButton.setBounds (b.reduced (2, 2));
    }
    r.removeFromTop (16);
    velArea = r.removeFromTop (124);
    {
        auto v = velArea.withTrimmedTop (34);
        curveArea = v.removeFromRight (110).reduced (4, 6);
        curveKnob.setBounds (v.removeFromLeft (v.getWidth() / 2).reduced (2, 0));
        floorKnob.setBounds (v.reduced (2, 0));
    }
    r.removeFromTop (12);
    ekitArea = r.removeFromTop (92);
    {
        auto e = ekitArea.withTrimmedTop (20);
        mapBox.setBounds (e.removeFromTop (28).reduced (2, 0));
        e.removeFromTop (8);
        onlyButton.setBounds (e.removeFromTop (28).reduced (2, 0));
    }
    r.removeFromTop (12);
    hatArea = r.removeFromTop (78);
    {
        auto h = hatArea.withTrimmedTop (20);
        hatBox.setBounds (h.removeFromTop (28).reduced (2, 0));
        h.removeFromTop (8);
        hatMeter = h.removeFromTop (16).reduced (2, 0);
    }
}

void PadPanel::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);
    const auto& p = engine.project;

    g.setColour (Pequod::Colours::mustard);
    g.setFont (heading (16.0f));
    auto title = titleArea;
    g.drawText (p.padName (track), title.removeFromTop (22), juce::Justification::centredLeft);
    g.setColour (Pequod::Colours::textDim);
    g.setFont (body (11.0f));
    g.drawText ("PAD " + juce::String (track + 1) + " OF " + juce::String (kTracks) + "  ·  PLAYED BY", title, juce::Justification::centredLeft);

    // its notes
    {
        auto n = notesArea.reduced (0, 4);
        g.setColour (Pequod::Colours::well);
        g.fillRoundedRectangle (n.toFloat(), 4.0f);
        const bool learning = engine.getLearningPad() == track;
        g.setColour (learning ? Pequod::Colours::mustard : Pequod::Colours::text);
        g.setFont (body (12.5f));
        g.drawFittedText (learning ? juce::String ("Hit the e-kit pad that should play it...") : padNotesText (p, track),
                          n.reduced (8, 4), juce::Justification::centredLeft, 3, 0.85f);
    }

    auto section = [&] (juce::Rectangle<int> a, const char* name)
    {
        g.setColour (Pequod::Colours::text);
        g.setFont (heading (11.0f));
        g.drawText (name, a.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (Pequod::Colours::line);
        g.drawHorizontalLine (a.getY() - 22, (float) a.getX(), (float) a.getRight());
    };
    section (velArea, "VELOCITY");
    section (ekitArea, "E-KIT");
    section (hatArea, "HI-HAT PEDAL");

    // the curve: played (across) -> sounds (up)
    {
        auto c = curveArea.toFloat();
        g.setColour (Pequod::Colours::well);
        g.fillRoundedRectangle (c, 3.0f);
        g.setColour (Pequod::Colours::line);
        g.drawLine (c.getX(), c.getBottom(), c.getRight(), c.getY(), 1.0f);
        juce::Path curve;
        const auto& pad = p.pads.pads[(size_t) track];
        for (int i = 0; i <= 40; ++i)
        {
            const float x = (float) i / 40.0f, y = pad.shape (x);
            const juce::Point<float> pt (c.getX() + x * c.getWidth(), c.getBottom() - y * c.getHeight());
            if (i == 0) curve.startNewSubPath (pt); else curve.lineTo (pt);
        }
        g.setColour (Pequod::Colours::mustard);
        g.strokePath (curve, juce::PathStrokeType (2.0f));
        g.setColour (Pequod::Colours::textDim);
        g.setFont (body (9.5f));
        g.drawText ("HIT", c.toNearestInt().removeFromBottom (12).reduced (4, 0), juce::Justification::centredRight);
    }
    g.setColour (Pequod::Colours::textDim);
    g.setFont (heading (10.0f));
    g.drawText ("CURVE", curveKnob.getBounds().withHeight (12).translated (0, -14), juce::Justification::centred);
    g.drawText ("FLOOR", floorKnob.getBounds().withHeight (12).translated (0, -14), juce::Justification::centred);

    // how open the hats are
    {
        auto m = hatMeter.toFloat();
        g.setColour (Pequod::Colours::well);
        g.fillRoundedRectangle (m, 3.0f);
        if (engine.hasHatPedal())
        {
            const float o = engine.getHatOpenness();
            g.setColour (Pequod::Colours::mustard);
            g.fillRoundedRectangle (m.withWidth (juce::jmax (4.0f, m.getWidth() * o)), 3.0f);
            g.setColour (Pequod::Colours::bg);
            g.setFont (heading (10.0f));
            g.drawText (o < 0.12f ? "CLOSED" : o > 0.85f ? "OPEN" : "HALF OPEN", m.toNearestInt(), juce::Justification::centred);
        }
        else
        {
            g.setColour (Pequod::Colours::textDim);
            g.setFont (body (10.5f));
            g.drawText ("no pedal heard yet", m.toNearestInt(), juce::Justification::centred);
        }
    }
}

//==============================================================================
TriggersPanel::TriggersPanel (DrumEngine& e) : engine (e)
{
    for (int i = 0; i < kTriggerInputs; ++i)
    {
        auto& r = rows[(size_t) i];
        auto& in = engine.project.triggers[(size_t) i];
        r.history.fill (-70.0f);
        r.on.setClickingTogglesState (true);
        r.on.setTooltip ("This trigger on or off");
        r.on.onClick = [this, i, &r]
        {
            engine.project.triggers[(size_t) i].on = r.on.getToggleState();
            r.on.setButtonText (r.on.getToggleState() ? "ON" : "OFF");
            if (onEdited) onEdited();
        };
        r.drum.setTooltip ("The drum it plays");
        r.drum.onChange = [this, i, &r] { engine.project.triggers[(size_t) i].track = r.drum.getSelectedId() - 1; if (onEdited) onEdited(); };
        for (auto* f : { "FULL", "LOW (kick)", "MID (snare, toms)", "HIGH (hats, cymbals)" }) r.focus.addItem (f, r.focus.getNumItems() + 1);
        r.focus.setTooltip ("What it listens to: the band of the recorded drum, so the other drums bleeding into its mic don't set it off");
        r.focus.onChange = [this, i, &r] { engine.project.triggers[(size_t) i].focus = r.focus.getSelectedId() - 1; if (onEdited) onEdited(); };

        r.thresh.setRange (-60.0, 0.0, 0.5);
        r.thresh.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        r.thresh.setTooltip ("THRESHOLD: a hit starts above this (the line on the scope)");
        r.thresh.onValueChange = [this, i, &r] { engine.project.triggers[(size_t) i].threshDb = (float) r.thresh.getValue(); repaint (r.scope); };
        r.range.setRange (3.0, 60.0, 0.5);
        r.range.textFromValueFunction = [] (double v) { return juce::String (v, 0) + " dB"; };
        r.range.setTooltip ("DYNAMICS: how far above the threshold a hit has to be to play at full velocity. Smaller: every hit loud; larger: the playing's dynamics come through");
        r.range.onValueChange = [this, i, &r] { engine.project.triggers[(size_t) i].rangeDb = (float) r.range.getValue(); };
        r.retrig.setRange (5.0, 500.0, 1.0);
        r.retrig.setSkewFactorFromMidPoint (60.0);
        r.retrig.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; };
        r.retrig.setTooltip ("RETRIGGER: the least time between hits (shorter for rolls and fast hats). The ring of a hit never sets it off again");
        r.retrig.onValueChange = [this, i, &r] { engine.project.triggers[(size_t) i].retrigMs = (float) r.retrig.getValue(); };
        for (auto* s : { &r.thresh, &r.range, &r.retrig })
        {
            styleKnob (*s);
            s->onDragEnd = [this] { if (onEdited) onEdited(); };
            addAndMakeVisible (s);
        }
        juce::ignoreUnused (in);
        for (auto* c : { (juce::Component*) &r.on, (juce::Component*) &r.drum, (juce::Component*) &r.focus }) addAndMakeVisible (c);
    }
    refresh();
    startTimerHz (30);
}

void TriggersPanel::refresh()
{
    for (int i = 0; i < kTriggerInputs; ++i)
    {
        auto& r = rows[(size_t) i];
        const auto& in = engine.project.triggers[(size_t) i];
        r.drum.clear (juce::dontSendNotification);
        for (int t = 0; t < kTracks; ++t) r.drum.addItem (juce::String (t + 1) + "  " + engine.project.padName (t), t + 1);
        r.drum.setSelectedId (in.track.load() + 1, juce::dontSendNotification);
        r.focus.setSelectedId (in.focus.load() + 1, juce::dontSendNotification);
        r.on.setToggleState (in.on.load(), juce::dontSendNotification);
        r.on.setButtonText (in.on.load() ? "ON" : "OFF");
        r.thresh.setValue (in.threshDb.load(), juce::dontSendNotification);
        r.range.setValue (in.rangeDb.load(), juce::dontSendNotification);
        r.retrig.setValue (in.retrigMs.load(), juce::dontSendNotification);
        for (auto* s : { &r.thresh, &r.range, &r.retrig }) s->updateText();
    }
    repaint();
}

void TriggersPanel::timerCallback()
{
    if (! isShowing()) { for (int i = 0; i < kTriggerInputs; ++i) { engine.popTriggerLevel (i); engine.popTriggerHit (i); } return; }
    for (int i = 0; i < kTriggerInputs; ++i)
    {
        auto& r = rows[(size_t) i];
        const float lvl = engine.popTriggerLevel (i);
        const float hit = engine.popTriggerHit (i);
        std::rotate (r.history.begin(), r.history.begin() + 1, r.history.end());
        std::rotate (r.hits.begin(), r.hits.begin() + 1, r.hits.end());
        r.history.back() = juce::Decibels::gainToDecibels (lvl, -70.0f);
        r.hits.back() = hit;
        if (hit > 0.0f) r.lastHit = hit;
    }
    repaint();
}

void TriggersPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 12);
    titleArea = r.removeFromTop (24);
    helpArea = r.removeFromTop (34);
    colArea = r.removeFromTop (16);
    const int rh = r.getHeight() / kTriggerInputs;
    for (auto& row : rows)
    {
        auto a = r.removeFromTop (rh).reduced (0, 3);
        row.area = a;
        auto x = a.reduced (8, 4);
        row.label = x.removeFromLeft (44);
        row.on.setBounds (x.removeFromLeft (50).withSizeKeepingCentre (50, 26));
        x.removeFromLeft (10);
        const int knobW = 70;
        row.retrig.setBounds (x.removeFromRight (knobW));
        row.range.setBounds (x.removeFromRight (knobW));
        row.thresh.setBounds (x.removeFromRight (knobW));
        x.removeFromRight (10);
        auto boxes = x.removeFromRight (190);
        row.drum.setBounds (boxes.removeFromTop (boxes.getHeight() / 2).reduced (0, 2));
        row.focus.setBounds (boxes.reduced (0, 2));
        x.removeFromRight (10);
        row.scope = x;
    }
}

void TriggersPanel::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);
    g.setColour (Pequod::Colours::mustard);
    g.setFont (heading (16.0f));
    g.drawText ("AUDIO TRIGGERS", titleArea, juce::Justification::centredLeft);
    g.setColour (Pequod::Colours::textDim);
    g.setFont (body (11.5f));
    g.drawFittedText (melville::isHosted()
                        ? "Cable a recorded drum (a tape track) into FULLER's TRIGGER IN on the patchbay: every hit plays the drum you pick, as hard as it was hit. Its own track stays as it was."
                        : "Your interface's inputs 1-8 (pick it in Settings): every hit on one plays the drum you pick, as hard as it was hit.",
                      helpArea, juce::Justification::topLeft, 2, 0.9f);

    g.setFont (heading (10.0f));
    for (int i = 0; i < kTriggerInputs; ++i)
    {
        const auto& r = rows[(size_t) i];
        const bool on = engine.project.triggers[(size_t) i].on.load();
        g.setColour (Pequod::Colours::panelHi.withAlpha (i % 2 ? 0.35f : 0.6f));
        g.fillRoundedRectangle (r.area.toFloat(), 4.0f);
        g.setColour (on ? Pequod::Colours::mustard : Pequod::Colours::textDim);
        g.setFont (heading (13.0f));
        g.drawText ("IN " + juce::String (i + 1), r.label, juce::Justification::centredLeft);

        // the scope: the input's level, the threshold and the hits it found
        auto s = r.scope.toFloat().reduced (0, 4);
        g.setColour (Pequod::Colours::well);
        g.fillRoundedRectangle (s, 3.0f);
        const float lo = -70.0f, hi = 0.0f;
        auto yFor = [&] (float db) { return s.getBottom() - (juce::jlimit (lo, hi, db) - lo) / (hi - lo) * s.getHeight(); };
        const int n = (int) r.history.size();
        juce::Path env;
        env.startNewSubPath (s.getX(), s.getBottom());
        for (int k = 0; k < n; ++k)
            env.lineTo (s.getX() + s.getWidth() * (float) k / (float) (n - 1), yFor (r.history[(size_t) k]));
        env.lineTo (s.getRight(), s.getBottom());
        env.closeSubPath();
        g.setColour ((on ? Pequod::Colours::mustardLo : Pequod::Colours::line).withAlpha (0.9f));
        g.fillPath (env);
        for (int k = 0; k < n; ++k)
            if (r.hits[(size_t) k] > 0.0f)
            {
                const float x = s.getX() + s.getWidth() * (float) k / (float) (n - 1);
                g.setColour (Pequod::Colours::mustard);
                g.fillRect (x - 1.0f, s.getBottom() - r.hits[(size_t) k] * s.getHeight(), 2.5f, r.hits[(size_t) k] * s.getHeight());
            }
        const float ty = yFor (engine.project.triggers[(size_t) i].threshDb.load());
        g.setColour (Pequod::Colours::danger.withAlpha (0.9f));
        g.drawHorizontalLine ((int) ty, s.getX(), s.getRight());

    }
    // the knobs' names, once, over the first row's knobs
    g.setColour (Pequod::Colours::textDim);
    g.setFont (heading (9.5f));
    auto col = [&] (juce::Rectangle<int> x, const char* name, juce::Justification j = juce::Justification::centred)
    {
        g.drawText (name, x.withY (colArea.getY()).withHeight (colArea.getHeight()), j);
    };
    col (rows[0].thresh.getBounds(), "THRESHOLD");
    col (rows[0].range.getBounds(), "DYNAMICS");
    col (rows[0].retrig.getBounds(), "RETRIGGER");
    col (rows[0].drum.getBounds(), "PLAYS  /  LISTENS TO", juce::Justification::centredLeft);
    col (rows[0].scope, "INPUT (THE RED LINE: THRESHOLD)", juce::Justification::centredLeft);
}

} // namespace thoreau
