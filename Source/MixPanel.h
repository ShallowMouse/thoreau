#pragma once

#include <JuceHeader.h>
#include "ThoreauLookAndFeel.h"
#include "DrumEngine.h"

namespace thoreau
{

//==============================================================================
/**
    The MIX page: a small desk for the mix out only. Each drum's fader, pan, mute and solo,
    the overheads and room (an acoustic kit's), and the master. The drums' own outputs (the
    close mics, a machine's voice outs) and the overheads and room stems don't change.
*/
class MixPanel : public juce::Component, private juce::Timer
{
public:
    explicit MixPanel (DrumEngine&);

    void refresh();
    std::function<void()> onEdited;
    std::function<void()> onMasterChanged;
    std::function<void (int)> onSelect;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Strip
    {
        int track = -1;              // a drum, or -1 overheads, -2 room, -3 master
        juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::TextBoxBelow };
        juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::TextButton mute { "M" }, solo { "S" };
        juce::Rectangle<int> area, nameArea, meter;
        float level = 0.0f;          // the meter (decaying)
    };

    juce::String nameOf (const Strip&) const;
    bool hasMics() const;

    DrumEngine& engine;
    std::vector<std::unique_ptr<Strip>> strips;
    juce::Rectangle<int> titleArea;
    bool showMics = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixPanel)
};

} // namespace thoreau
