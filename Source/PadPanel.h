#pragma once

#include <JuceHeader.h>
#include "ThoreauLookAndFeel.h"
#include "DrumEngine.h"
#include "Roles.h"

namespace thoreau
{

//==============================================================================
/** Playing the kit from an e-kit or pads: the selected drum's notes (learn them), its velocity
    curve, and the e-kit's map and hi-hat pedal. */
class PadPanel : public juce::Component, private juce::Timer
{
public:
    explicit PadPanel (DrumEngine&);

    void setTrack (int t);
    void refresh();
    std::function<void()> onEdited;               // (save: FULLER's settings, not the project)
    std::function<void (const juce::String&)> onMessage;

    void learn (int track);
    void clearNotes (int track);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    DrumEngine& engine;
    int track = 0;
    juce::TextButton learnButton { "LEARN" }, clearButton { "CLEAR" }, onlyButton { "E-KIT NOTES ONLY" };
    juce::Slider curveKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                 floorKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::ComboBox mapBox, hatBox;
    juce::Rectangle<int> titleArea, notesArea, velArea, curveArea, ekitArea, hatArea, hatMeter;
    float shownOpen = -1.0f;
    int shownLearning = -2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadPanel)
};

//==============================================================================
/** Audio in -> drums: eight trigger inputs, each listening to a recorded drum and playing one of FULLER's. */
class TriggersPanel : public juce::Component, private juce::Timer
{
public:
    explicit TriggersPanel (DrumEngine&);
    void refresh();
    std::function<void()> onEdited;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Row
    {
        juce::TextButton on { "OFF" };
        juce::ComboBox drum, focus;
        juce::Slider thresh { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                     range  { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
                     retrig { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Rectangle<int> area, label, scope;
        std::array<float, 160> history {};       // level (dB), newest last
        std::array<float, 160> hits {};          // a hit's velocity where it landed
        float lastHit = 0.0f;
    };

    DrumEngine& engine;
    std::array<Row, kTriggerInputs> rows;
    juce::Rectangle<int> titleArea, helpArea, colArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TriggersPanel)
};

} // namespace thoreau
