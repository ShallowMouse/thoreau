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
    std::function<void (const juce::String&)> onMessage;
    /** Where your own kits are kept (FULLER's settings folder). */
    juce::File library;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    DrumEngine& engine;
    juce::ComboBox kitBox;
    juce::Rectangle<int> titleArea, descArea, outsArea;
    juce::Array<juce::File> userKits;
    void fillKitBox();
    void saveKitAs();
};

} // namespace thoreau
