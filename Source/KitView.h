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
    sequencer, MIDI, an e-kit or the audio triggers light it up. Every drum is drawn as what it
    is (a drum from another kit in that kit's finish and size; a drum machine's voice as an
    electronic pad; a Simmons as a hexagon). A drum machine kit is the machine's front panel.
    A drum's rim (the snare's, the hats') plays its other sound. Right-click to learn an e-kit pad.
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
    enum class Shape { kick, drum, floorTom, hats, cymbal, pad, ePad, eKick, hexPad, cowbell, tambourine, gong, claps };

    struct Piece
    {
        int track = -1;              // what the head / bow plays
        int edgeTrack = -1;          // the rim / edge (-1: the same)
        int bellTrack = -1;          // ride bell, hat pedal
        Shape shape = Shape::drum;
        juce::Point<float> c;        // (virtual 1600 x 900)
        float rx = 100.0f, ry = 36.0f, depth = 80.0f;
        float tilt = 0.0f;           // cymbals
        // what it is: its own kit's finish, and what made it
        Kind kind = Kind::analog;
        juce::Colour shell, shellHi, hoop;
        juce::String madeBy;         // (an electronic pad's name plate)
        bool dark = false;           // (a china, a dark ride)
    };

    // a drum machine's front panel
    enum class Machine { keys, buttons, pads, mpc };
    struct MachineStyle
    {
        Machine layout = Machine::keys;
        juce::Colour plate, plateHi, ink, accent, keyInk;
        std::array<juce::Colour, 4> keys;          // in groups of three (the 808's red, orange, yellow, cream)
        bool wood = false, lcd = false;
        juce::String maker;
    };
    struct Key { int track; juce::Rectangle<float> r; };

    void layoutPieces();
    void layoutMachine();
    void dress (Piece&) const;
    juce::AffineTransform toScreen() const;
    /** The pad under a point (and how hard: 0..1). */
    int hitTest (juce::Point<float> screen, float& velocity, juce::String* what = nullptr) const;

    void drawPiece (juce::Graphics&, const Piece&) const;
    void drawDrum (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawKick (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawCymbal (juce::Graphics&, const Piece&, float glow, float wobble, bool sel, bool hats) const;
    void drawPad (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawEPad (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawHexPad (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawCowbell (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawTambourine (juce::Graphics&, const Piece&, float glow, float wobble, bool sel) const;
    void drawGong (juce::Graphics&, const Piece&, float glow, float wobble, bool sel) const;
    void drawClaps (juce::Graphics&, const Piece&, float glow, bool sel) const;
    void drawStand (juce::Graphics&, juce::Point<float> top, juce::Point<float> floor, bool tripod) const;
    void drawLabel (juce::Graphics&, const Piece&) const;
    void drawMachine (juce::Graphics&) const;
    float glowOf (const Piece&) const;
    bool isSelected (const Piece&) const;
    bool isLearning (const Piece&) const;

    void timerCallback() override;

    DrumEngine& engine;
    std::vector<Piece> pieces;           // back to front
    KitRoles roles;
    bool machine = false;
    MachineStyle style;
    std::vector<Key> keys;
    std::array<float, kTracks> flash {}, wobble {};
    int selected = 0, hover = -1;
    float pulse = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KitView)
};

} // namespace thoreau
