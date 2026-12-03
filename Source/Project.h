#pragma once

#include "DrumVoices.h"
#include "Kits.h"
#include <juce_data_structures/juce_data_structures.h>
#include <memory>
#include <vector>

namespace thoreau
{

constexpr int kPatterns = 16;       // A .. P
constexpr int kMaxSteps = 64;
constexpr int kSongMax  = 128;

/** Step values: 0 off, 1 soft, 2 normal, 3 accent. */
inline float stepVelocity (int v) noexcept { return v <= 0 ? 0.0f : v == 1 ? 0.45f : v == 2 ? 0.78f : 1.0f; }
inline juce::String patternName (int p) { return juce::String::charToString ((juce::juce_wchar) ('A' + juce::jlimit (0, kPatterns - 1, p))); }

//==============================================================================
/** A track's sound and mixer settings. Atomics: written by the UI, read by the audio thread. */
struct TrackSettings
{
    std::atomic<float> tune { 0.0f }, decay { 0.5f }, tone { 0.5f }, snap { 0.5f };
    std::atomic<float> levelDb { 0.0f }, pan { 0.0f };
    std::atomic<bool> mute { false }, solo { false };         // the pattern row's: the drum doesn't play
    std::atomic<bool> mixMute { false }, mixSolo { false };   // the MIX page's: the mix out only (levelDb and pan are its too)
    std::atomic<int> midiNote { 36 };
    std::atomic<int> pieceKit { -1 };                   // play this drum from another kit (-1 = the project's kit)
    std::atomic<const Sample*> sample { nullptr };      // owned by the Project's SampleStore

    VoiceParams voiceParams() const noexcept { return { tune.load(), decay.load(), tone.load(), snap.load() }; }
};

//==============================================================================
/** Playing the drums from an e-kit or pads: which notes play each drum, how hard. Your kit's, not the
    song's: saved with FULLER's settings, and the same whatever project or kit is loaded. */
struct PadTrigger
{
    std::array<std::atomic<juce::uint64>, 2> notes {};    // MIDI notes that play this pad (bit n = note n), as well as its own
    std::atomic<float> curve { 0.0f };                    // -1 soft (light hits come up) .. 0 as played .. +1 hard (it takes a whack)
    std::atomic<float> floor { 0.0f };                    // the quietest it plays, 0..1

    bool has (int note) const noexcept
    {
        return juce::isPositiveAndBelow (note, 128) && ((notes[(size_t) (note >> 6)].load (std::memory_order_relaxed) >> (note & 63)) & 1u) != 0;
    }
    void set (int note, bool on) noexcept
    {
        if (! juce::isPositiveAndBelow (note, 128)) return;
        auto& w = notes[(size_t) (note >> 6)];
        const auto bit = (juce::uint64) 1 << (note & 63);
        if (on) w.fetch_or (bit); else w.fetch_and (~bit);
    }
    void clearNotes() noexcept { notes[0] = 0; notes[1] = 0; }
    /** A played velocity (0..1) through the curve and floor. */
    float shape (float v) const noexcept
    {
        const float c = curve.load (std::memory_order_relaxed);
        v = juce::jlimit (0.0f, 1.0f, v);
        v = std::pow (v, std::pow (3.0f, c));            // (soft < 1 < hard)
        const float f = floor.load (std::memory_order_relaxed);
        return f + (1.0f - f) * v;
    }
};

struct PadTriggers
{
    std::array<PadTrigger, kTracks> pads;
    std::atomic<int> hatCC { 4 };            // the hi-hat pedal's controller (4 on most e-kits), -1 = none
    std::atomic<bool> padsOnly { false };    // play only the e-kit notes (not each kit's own GM notes)

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement&);
};

//==============================================================================
/** Audio in -> a drum: replacing (or doubling) recorded drums. The song's: saved with the project. */
constexpr int kTriggerInputs = 8;
struct TriggerInput
{
    enum Focus { full, low, mid, high };
    std::atomic<bool> on { false };
    std::atomic<int> track { 0 };            // the drum it plays
    std::atomic<int> focus { full };         // the band it listens to (low: kick, mid: snare and toms, high: hats and cymbals)
    std::atomic<float> threshDb { -30.0f };  // a hit starts above this
    std::atomic<float> rangeDb { 24.0f };    // from the threshold to full velocity
    std::atomic<float> retrigMs { 40.0f };   // the least time between hits
};

/** One pattern: up to 64 steps per track. */
struct Pattern
{
    std::atomic<int> length { 16 };                 // steps
    std::atomic<int> stepsPerBeat { 4 };            // 4 = 16ths, 3 = 8th triplets, 2 = 8ths, 8 = 32nds
    std::array<std::array<std::atomic<uint8_t>, kMaxSteps>, kTracks> steps;
    // the feel of a step played in (live record): its exact velocity (1..127; 0 = by its level) and how
    // early or late it was (-64..63 = half a step early .. half a step late). Cleared when the step's edited.
    std::array<std::array<std::atomic<uint8_t>, kMaxSteps>, kTracks> vel;
    std::array<std::array<std::atomic<int8_t>, kMaxSteps>, kTracks> nudge;

    Pattern() { clear(); }
    void clear() noexcept
    {
        for (auto& t : steps) for (auto& s : t) s.store (0);
        for (auto& t : vel) for (auto& s : t) s.store (0);
        for (auto& t : nudge) for (auto& s : t) s.store (0);
    }
    void clearFeel (int t, int s) noexcept { vel[(size_t) t][(size_t) s] = 0; nudge[(size_t) t][(size_t) s] = 0; }
    /** The velocity a step plays at. */
    float velocityAt (int t, int s) const noexcept
    {
        const int v = vel[(size_t) t][(size_t) s].load (std::memory_order_relaxed);
        return v > 0 ? (float) v / 127.0f : stepVelocity (steps[(size_t) t][(size_t) s].load (std::memory_order_relaxed));
    }
    bool isEmpty() const noexcept { for (auto& t : steps) for (auto& s : t) if (s.load() != 0) return false; return true; }
    void copyFrom (const Pattern& o) noexcept
    {
        length = o.length.load(); stepsPerBeat = o.stepsPerBeat.load();
        for (int t = 0; t < kTracks; ++t) for (int s = 0; s < kMaxSteps; ++s)
        {
            steps[(size_t) t][(size_t) s] = o.steps[(size_t) t][(size_t) s].load();
            vel[(size_t) t][(size_t) s] = o.vel[(size_t) t][(size_t) s].load();
            nudge[(size_t) t][(size_t) s] = o.nudge[(size_t) t][(size_t) s].load();
        }
    }
    /** Length in beats. */
    double beats() const noexcept { return (double) juce::jmax (1, length.load()) / (double) juce::jmax (1, stepsPerBeat.load()); }
};

/** Song: a chain of patterns, each played a number of times. */
struct SongEntry { int pattern = 0; int repeats = 1; };

//==============================================================================
/**
    Everything THOREAU saves: kit, patterns, song, tempo. Real-time safe to read from
    the audio thread (atomics; samples are never freed while they might be playing).
*/
class Project
{
public:
    Project();

    std::array<TrackSettings, kTracks> tracks;
    PadTriggers pads;                                    // (FULLER's settings, not the project's)
    std::array<TriggerInput, kTriggerInputs> triggers;
    std::array<Pattern, kPatterns> patterns;

    // The kit: its drums, and its mics and mix bus (KitBus)
    std::atomic<int> kit { 0 };
    std::atomic<float> closeDb { 0.0f }, ohDb { -60.0f }, roomDb { -60.0f }, compAmount { 0.0f }, tapeAmount { 0.0f };
    std::atomic<bool> ohMute { false }, roomMute { false };       // (the MIX page's overheads and room: the mix out only)

    /** Message thread: change kit. Each drum's sound knobs, level, pan and MIDI note go back to
        the kit's, as do the kit knobs. Patterns, mutes / solos and loaded samples stay. */
    void setKit (int kitIndex);
    /** Your own kit: the kit it's built on, each pad's drum (its kit, sound knobs, sample, note) and the
        mix (levels, pans, overheads, room). Saved in your library, loaded into any project. */
    std::unique_ptr<juce::XmlElement> userKitToXml (const juce::String& name) const;
    juce::String userKitName;           // (message thread) the kit of yours this started from, if any
    /** Message thread: loads one (the engine's kitChanged() after). False if it isn't one. */
    bool loadUserKit (const juce::XmlElement&, juce::String& error);
    /** Puts a kit's starter beat in pattern `a` and its fill in `b` (and its tempo and swing). */
    void loadGroove (int kitIndex, int a, int b);
    /** What a pad plays (any thread). */
    const SlotDef& slotFor (int track) const noexcept
    {
        const int pk = tracks[(size_t) track].pieceKit.load (std::memory_order_relaxed);
        return kitAt (pk >= 0 ? pk : kit.load (std::memory_order_relaxed)).slots[(size_t) track];
    }
    juce::String padName (int track) const { return slotFor (track).name; }

    std::atomic<double> bpm { 120.0 };
    std::atomic<int> beatsPerBar { 4 };
    std::atomic<float> swing { 50.0f };          // 50 (straight) .. 75 %
    std::atomic<float> masterDb { 0.0f };

    // Song (audio thread reads songLength entries; the UI edits them in place)
    std::array<std::atomic<int>, kSongMax> songPattern, songRepeats;
    std::atomic<int> songLength { 0 };
    std::atomic<bool> songLoops { false };

    std::vector<SongEntry> getSong() const;
    void setSong (const std::vector<SongEntry>&);
    /** Total length of the song in beats. */
    double songBeats() const noexcept;

    //==========================================================================
    // Samples (message thread)
    bool loadSample (int track, const juce::File&, juce::String& error);
    void clearSample (int track);
    juce::File getSampleFile (int track) const;
    /** Frees samples nobody can still be playing (call from a timer). */
    void collectGarbage();

    //==========================================================================
    void resetToDefault();                 // default kit, a starter beat in A
    std::unique_ptr<juce::XmlElement> toXml() const;
    bool fromXml (const juce::XmlElement&, juce::String& error);

    bool save (const juce::File&, juce::String& error) const;
    bool load (const juce::File&, juce::String& error);

    /** Bumped by every change the UI should redraw for (message thread). */
    std::atomic<int> version { 0 };
    void changed() noexcept { version.fetch_add (1); }

private:
    std::array<std::unique_ptr<Sample>, kTracks> ownedSamples;
    struct Dead { std::unique_ptr<Sample> sample; juce::uint32 at; };
    std::vector<Dead> graveyard;
};

} // namespace thoreau
