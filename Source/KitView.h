#pragma once

#include <JuceHeader.h>
#include "ThoreauLookAndFeel.h"
#include "DrumEngine.h"
#include "Roles.h"

namespace thoreau
{

//==============================================================================
/**
    The kit, drawn: click a drum to play it (harder in the middle), see every hit from the
    sequencer, MIDI, an e-kit or the audio triggers light it up. A drum's rim (the snare's, the
    hats') plays its other sound. Right-click to learn an e-kit pad's note for it.
*/
class KitView : public juce::Component,
                public juce::SettableTooltipClient,
                private juce::Timer
{
public:
    explicit KitView (DrumEngine&);

    /** After the kit (or a pad's kit) changes. */
    void refresh();
    void setSelected (int track);
    int getSelected() const noexcept { return selected; }
    std::function<void (int)> onSelect;
    std::function<void (int)> onLearn;            // right-click > learn
    std::function<void (int)> onClearNotes;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    enum class Shape { kick, drum, floorTom, hats, cymbal, pad };

    struct Piece
    {
        int track = -1;              // what the head / bow plays
        int edgeTrack = -1;          // the rim / edge (-1: the same)
        int bellTrack = -1;          // ride bell, hat pedal
        Shape shape = Shape::drum;
        juce::Point<float> c;        // (virtual 1600 x 900)
        float rx = 100.0f, ry = 36.0f, depth = 80.0f;
        float tilt = 0.0f;           // cymbals
    };

    void layoutPieces();
    juce::AffineTransform toScreen() const;
    /** The pad under a point (and how hard: 0..1). */
    int hitTest (juce::Point<float> screen, float& velocity, juce::String* what = nullptr) const;

    void drawPiece (juce::Graphics&, const Piece&) const;
    void drawDrum (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawKick (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawCymbal (juce::Graphics&, const Piece&, float glow, float wobble, bool sel, bool hats) const;
    void drawPad (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawStand (juce::Graphics&, juce::Point<float> top, juce::Point<float> floor, bool tripod) const;
    void drawLabel (juce::Graphics&, const Piece&) const;
    float glowOf (const Piece&) const;
    bool isSelected (const Piece&) const;
    bool isLearning (const Piece&) const;

    void timerCallback() override;

    DrumEngine& engine;
    std::vector<Piece> pieces;           // back to front
    KitRoles roles;
    std::array<float, kTracks> flash {}, wobble {};
    juce::Colour shell, shellHi, hoop;
    int selected = 0, hover = -1;
    float pulse = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KitView)
};

} // namespace thoreau
