#pragma once

#include "Project.h"

namespace thoreau
{

//==============================================================================
/** What a pad is in a drum kit, whatever the kit calls it: where the kit view draws it and which
    e-kit notes play it. */
enum class Role : uint8_t
{
    kick, snare, rimshot, sidestick, hatClosed, hatOpen, hatPedal, tom,
    crash, ride, rideBell, china, splash, perc
};

struct KitRoles
{
    std::array<Role, kTracks> role {};
    std::array<int, kTracks> tomRank {};      // toms high (0) to low; -1 for the rest
    int toms = 0;
    std::array<int, kTracks> cymbalRank {};   // crashes in order (left first); -1 for the rest
    int crashes = 0;

    /** The first pad with this role (-1 if the kit has none). */
    int find (Role r, int nth = 0) const noexcept
    {
        for (int t = 0; t < kTracks; ++t)
            if (role[(size_t) t] == r && nth-- == 0) return t;
        return -1;
    }
    int tom (int rank) const noexcept
    {
        for (int t = 0; t < kTracks; ++t) if (tomRank[(size_t) t] == rank) return t;
        return -1;
    }
};

inline Role roleOf (const SlotDef& s) noexcept
{
    const auto n = s.name.toUpperCase();
    if (s.model.kind == Kind::analog)
    {
        switch (s.model.analog)
        {
            case Instrument::kick:      return Role::kick;
            case Instrument::snare:     return n.contains ("CLAP") ? Role::perc : Role::snare;
            case Instrument::clap:      return Role::perc;
            case Instrument::rim:       return Role::rimshot;
            case Instrument::closedHat: return Role::hatClosed;
            case Instrument::openHat:   return Role::hatOpen;
            case Instrument::lowTom: case Instrument::midTom: case Instrument::highTom:
                                        return n.contains ("CONGA") || n.contains ("BONGO") ? Role::perc : Role::tom;
            case Instrument::crash:     return n.contains ("RIDE") ? Role::ride : Role::crash;
            case Instrument::ride:      return Role::ride;
            case Instrument::cowbell:   return Role::perc;
        }
    }
    switch (s.model.kind)
    {
        case Kind::kick:      return Role::kick;
        case Kind::snare: case Kind::brush: case Kind::sweep: return Role::snare;
        case Kind::rimshot:   return Role::rimshot;
        case Kind::sidestick: return Role::sidestick;
        case Kind::tom:       return n.contains ("CONGA") || n.contains ("BONGO") ? Role::perc : Role::tom;
        case Kind::hatClosed: return Role::hatClosed;
        case Kind::hatOpen:   return Role::hatOpen;
        case Kind::hatPedal:  return Role::hatPedal;
        case Kind::crash:     return Role::crash;
        case Kind::ride:      return Role::ride;
        case Kind::rideBell:  return Role::rideBell;
        case Kind::china:     return Role::china;
        case Kind::splash:    return Role::splash;
        case Kind::gong:      return Role::china;
        case Kind::simmons:   return n.contains ("KICK") || n.contains ("BASS") ? Role::kick
                                   : n.contains ("SNARE") ? Role::snare : n.contains ("RIM") ? Role::rimshot : Role::tom;
        default:              return n.contains ("KICK") || n.contains ("BASS DRUM") ? Role::kick
                                   : n.contains ("SNARE") ? Role::snare : Role::perc;
    }
}

/** The kit as it is (each pad's own kit, if it plays one from another). */
inline KitRoles kitRoles (const Project& p)
{
    KitRoles k;
    std::vector<std::pair<float, int>> toms, crashes;
    for (int t = 0; t < kTracks; ++t)
    {
        const auto& s = p.slotFor (t);
        k.role[(size_t) t] = roleOf (s);
        k.tomRank[(size_t) t] = k.cymbalRank[(size_t) t] = -1;
        if (k.role[(size_t) t] == Role::tom)
        {
            // high to low: by pitch, or by name where the pitch says nothing (the synth toms)
            float pitch = s.model.pitch;
            const auto n = s.name.toUpperCase();
            if (s.model.kind == Kind::analog)
                pitch = s.model.analog == Instrument::highTom ? 300.0f : s.model.analog == Instrument::midTom ? 200.0f : 120.0f;
            if (n.contains ("FLOOR") || n.contains ("LOW")) pitch -= 1000.0f;
            else if (n.contains ("HIGH") || n.contains ("HI ")) pitch += 1000.0f;
            else if (n.contains ("TOM 1")) pitch += 500.0f;
            else if (n.contains ("TOM 4")) pitch -= 500.0f;
            toms.push_back ({ -pitch, t });
        }
        else if (k.role[(size_t) t] == Role::crash)
            crashes.push_back ({ (float) t, t });
    }
    std::stable_sort (toms.begin(), toms.end());
    for (size_t i = 0; i < toms.size(); ++i) k.tomRank[(size_t) toms[i].second] = (int) i;
    k.toms = (int) toms.size();
    for (size_t i = 0; i < crashes.size(); ++i) k.cymbalRank[(size_t) crashes[i].second] = (int) i;
    k.crashes = (int) crashes.size();
    return k;
}

/** "D1 38, E1 40": the notes that play a pad (its kit's own first, unless only the e-kit's play). */
inline juce::String padNotesText (const Project& p, int t)
{
    juce::StringArray s;
    auto name = [] (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3) + " " + juce::String (n); };
    const int own = p.tracks[(size_t) t].midiNote.load();
    if (! p.pads.padsOnly.load()) s.add (name (own));
    for (int n = 0; n < 128; ++n)
        if (p.pads.pads[(size_t) t].has (n) && (n != own || p.pads.padsOnly.load())) s.add (name (n));
    return s.isEmpty() ? juce::String ("no notes") : s.joinIntoString (", ");
}

//==============================================================================
/** The notes an e-kit sends for each part of the kit. */
enum class EkitMap { generalMidi, roland };

inline juce::String ekitMapName (EkitMap m)
{
    return m == EkitMap::roland ? "Roland V-Drums (TD)" : "General MIDI (Alesis, most kits)";
}

/** Sets each pad's e-kit notes for this kit (replacing what they had). */
inline void applyEkitMap (Project& p, EkitMap m)
{
    const auto k = kitRoles (p);
    for (auto& pad : p.pads.pads) pad.clearNotes();
    auto give = [&] (int track, std::initializer_list<int> notes)
    {
        if (track < 0) return;
        for (int n : notes) p.pads.pads[(size_t) track].set (n, true);
    };
    auto first = [&] (std::initializer_list<int> tracks) { for (int t : tracks) if (t >= 0) return t; return -1; };
    const bool roland = m == EkitMap::roland;

    const int kick = k.find (Role::kick), snare = k.find (Role::snare);
    const int rim = first ({ k.find (Role::rimshot), snare }), xstick = first ({ k.find (Role::sidestick), k.find (Role::rimshot), snare });
    const int hc = first ({ k.find (Role::hatClosed), k.find (Role::hatPedal) }), ho = first ({ k.find (Role::hatOpen), hc });
    const int hp = first ({ k.find (Role::hatPedal), hc });
    const int crash1 = first ({ k.find (Role::crash, 0), k.find (Role::china), k.find (Role::splash) });
    const int crash2 = first ({ k.find (Role::crash, 1), k.find (Role::china), k.find (Role::splash), crash1 });
    const int ride = first ({ k.find (Role::ride), crash2 }), bell = first ({ k.find (Role::rideBell), ride });

    give (kick, { 36, 35 });
    give (snare, { 38 });
    give (rim, { 40 });
    give (xstick, { 37 });
    give (hc, roland ? std::initializer_list<int> { 42, 22 } : std::initializer_list<int> { 42 });
    give (ho, roland ? std::initializer_list<int> { 46, 26 } : std::initializer_list<int> { 46 });
    give (hp, { 44 });
    give (crash1, roland ? std::initializer_list<int> { 49, 55 } : std::initializer_list<int> { 49 });
    give (crash2, roland ? std::initializer_list<int> { 57, 52 } : std::initializer_list<int> { 57 });
    give (ride, roland ? std::initializer_list<int> { 51, 59 } : std::initializer_list<int> { 51 });
    give (bell, { 53 });
    give (first ({ k.find (Role::china), crash2 }), roland ? std::initializer_list<int> {} : std::initializer_list<int> { 52 });
    give (first ({ k.find (Role::splash), crash1 }), roland ? std::initializer_list<int> {} : std::initializer_list<int> { 55 });

    // toms: the e-kit's high, mid, floor (and a 4th) onto the kit's toms, high to low
    const int nt = k.toms;
    auto tomFor = [&] (int e) { return nt == 0 ? -1 : k.tom (nt >= 3 ? juce::jmin (e, nt - 1) : nt == 2 ? (e <= 1 ? 0 : 1) : 0); };
    give (tomFor (0), roland ? std::initializer_list<int> { 48, 50 } : std::initializer_list<int> { 48, 50 });
    give (tomFor (1), roland ? std::initializer_list<int> { 45, 47 } : std::initializer_list<int> { 45, 47 });
    give (tomFor (2), roland ? std::initializer_list<int> { 43, 58 } : std::initializer_list<int> { 43, 41 });
    if (roland) give (tomFor (3), { 41, 39 });
}

} // namespace thoreau
