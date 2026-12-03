#include "KitPanel.h"

namespace thoreau
{

using namespace Pequod;

KitPanel::KitPanel (DrumEngine& e) : engine (e)
{
    for (int i = 0; i < (int) kits().size(); ++i)
    {
        if (i == 1) kitBox.addSeparator();
        kitBox.addItem (kits()[(size_t) i].name, i + 1);
    }
    kitBox.setTooltip ("The kit. Changing it resets each drum's sound knobs, level and pan to the kit's (patterns stay)");
    kitBox.onChange = [this]
    {
        const int k = kitBox.getSelectedId() - 1;
        if (k < 0 || k == engine.project.kit.load()) return;
        engine.project.setKit (k);
        engine.kitChanged();
        refresh();
        if (onKitChanged) onKitChanged();
    };
    addAndMakeVisible (kitBox);
    refresh();
}

void KitPanel::refresh()
{
    kitBox.setSelectedId (engine.project.kit.load() + 1, juce::dontSendNotification);
    repaint();
}

void KitPanel::resized()
{
    auto r = getLocalBounds().reduced (24, 8);
    titleArea = r.removeFromTop (30);
    kitBox.setBounds (titleArea.withTrimmedLeft (50).reduced (0, 3));
    descArea = r.removeFromTop (44);
    outsArea = r;
}

void KitPanel::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);
    g.setColour (Pequod::Colours::mustard);
    g.setFont (heading (16.0f));
    g.drawText ("KIT", titleArea.withWidth (46), juce::Justification::centredLeft);

    const auto& kit = kitAt (engine.project.kit);
    g.setColour (Pequod::Colours::textDim);
    g.setFont (body (11.5f));
    g.drawFittedText (kit.description, descArea, juce::Justification::topLeft, 3, 0.9f);

    // its outputs, as the real thing has them
    auto r = outsArea.reduced (0, 2);
    g.setFont (heading (10.5f));
    g.setColour (Pequod::Colours::text);
    g.drawText ("OUTPUTS", r.removeFromTop (16), juce::Justification::centredLeft);
    const bool mics = KitBus::hasMics (engine.project.kit.load());
    juce::StringArray outs;
    outs.add (mics ? "12 close mics" : "12 voice outs");
    if (mics) { outs.add ("overheads L/R"); outs.add ("room L/R"); }
    outs.add ("mix L/R");
    // a row of jacks, labelled
    const int n = outs.size();
    const float w = (float) r.getWidth() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        auto cell = juce::Rectangle<float> ((float) r.getX() + w * (float) i, (float) r.getY(), w, (float) r.getHeight());
        const auto c = cell.removeFromTop (28.0f).getCentre();
        g.setColour (juce::Colour (0xff0b0b0b));
        g.fillEllipse (c.x - 9.0f, c.y - 9.0f, 18.0f, 18.0f);
        g.setColour (juce::Colour (0xff9a9a9a));
        g.drawEllipse (c.x - 9.0f, c.y - 9.0f, 18.0f, 18.0f, 2.0f);
        g.setColour (juce::Colour (0xff000000));
        g.fillEllipse (c.x - 4.0f, c.y - 4.0f, 8.0f, 8.0f);
        g.setColour (Pequod::Colours::textDim);
        g.setFont (body (10.5f));
        g.drawFittedText (outs[i], cell.toNearestInt(), juce::Justification::centredTop, 2, 0.85f);
    }
}

} // namespace thoreau
