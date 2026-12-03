#pragma once

#include <JuceHeader.h>
#include "ThoreauLookAndFeel.h"
#include "DrumEngine.h"

namespace thoreau
{

//==============================================================================
/** The kit: which one, and its outputs (as a real kit's or drum machine's: no mixer here, the desk mixes). */
class KitPanel : public juce::Component
{
public:
    explicit KitPanel (DrumEngine&);

    /** After a project load or a kit change from elsewhere. */
    void refresh();

    std::function<void()> onKitChanged;      // the drums' settings changed too
    std::function<void()> onEdited;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    DrumEngine& engine;
    juce::ComboBox kitBox;
    juce::Rectangle<int> titleArea, descArea, outsArea;
};

} // namespace thoreau
