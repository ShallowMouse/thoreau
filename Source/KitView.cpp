#include "KitView.h"
#include "Wear.h"

namespace thoreau
{

using namespace Pequod;

namespace
{
    constexpr float vw = 1600.0f, vh = 900.0f;      // the stage the kit is laid out on
    constexpr float floorY = 870.0f;

    /** A drum's finish: each kit has its own (the same every time). */
    struct Finish { juce::Colour shell, hi, hoop; };
    Finish finishFor (const KitDef& k)
    {
        static const Finish acoustic[] = {
            { juce::Colour (0xff5a1a17), juce::Colour (0xffa0443a), juce::Colour (0xffc9c9c4) },   // oxblood lacquer
            { juce::Colour (0xff6b4423), juce::Colour (0xffc08a50), juce::Colour (0xffcfcfca) },   // natural maple
            { juce::Colour (0xff141414), juce::Colour (0xff4a4a4a), juce::Colour (0xffd2d2cd) },   // black
            { juce::Colour (0xff3d5a6e), juce::Colour (0xff8fb0c4), juce::Colour (0xffcfcfca) },   // blue sparkle
            { juce::Colour (0xffd8d2c2), juce::Colour (0xfff6f2e8), juce::Colour (0xffbdbdb8) },   // white marine pearl
            { juce::Colour (0xff7a6a3a), juce::Colour (0xffd6c27a), juce::Colour (0xffcfcfca) },   // champagne sparkle
        };
        static const Finish machine[] = {
            { juce::Colour (0xff2a2b2d), juce::Colour (0xff5d6066), juce::Colour (0xff9a9da2) },   // grey
            { juce::Colour (0xff1c1c1e), juce::Colour (0xff4a4c52), juce::Colour (0xff8e9094) },   // charcoal
        };
        // Topper Headon's silver mirror-finish Pearl
        if (k.name == "TOPPER '79")
            return { juce::Colour (0xff8e9296), juce::Colour (0xffeef1f3), juce::Colour (0xffd8dadc) };
        const auto h = (juce::uint32) k.name.hashCode();
        return k.acoustic ? acoustic[h % 6] : machine[h % 2];
    }

    float ellipseDistance (juce::Point<float> p, juce::Point<float> c, float rx, float ry, float tilt = 0.0f)
    {
        auto d = (p - c).rotatedAboutOrigin (-tilt);
        return std::sqrt ((d.x * d.x) / (rx * rx) + (d.y * d.y) / (ry * ry));
    }
}

//==============================================================================
KitView::KitView (DrumEngine& e) : engine (e)
{
    setRepaintsOnMouseActivity (false);
    refresh();
    startTimerHz (40);
}

void KitView::refresh()
{
    roles = kitRoles (engine.project);
    machine = ! KitBus::hasMics (engine.project.kit.load());
    pieces.clear();
    keys.clear();
    if (machine) layoutMachine(); else layoutPieces();
    repaint();
}

void KitView::dress (Piece& p) const
{
    // the drum as it is: its own kit's finish, its kind, its size
    if (p.track < 0) return;
    const auto& pr = engine.project;
    const int pk = pr.tracks[(size_t) p.track].pieceKit.load();
    const auto& kit = kitAt (pk >= 0 ? pk : pr.kit.load());
    const auto& slot = pr.slotFor (p.track);
    const auto f = finishFor (kit);
    p.shell = f.shell; p.shellHi = f.hi; p.hoop = f.hoop;
    p.kind = slot.model.kind;
    p.madeBy = kit.name;
    const float pitch = slot.model.pitch;
    const bool electronic = slot.model.kind == Kind::analog || ! kit.acoustic || slot.model.machine > 0.0f
                            || pr.tracks[(size_t) p.track].sample.load() != nullptr;
    if (pr.tracks[(size_t) p.track].sample.load() != nullptr) p.madeBy = "SAMPLE";

    switch (p.shape)
    {
        case Shape::kick:
            if (electronic) { p.shape = Shape::eKick; break; }
            if (slot.model.kind == Kind::simmons)       // a hexagon on its side, on a kick stand
            {
                p.shape = Shape::hexPad; p.rx = 150.0f; p.ry = 120.0f; p.c.y -= 20.0f;
                break;
            }
            p.rx = p.ry = juce::jlimit (140.0f, 205.0f, juce::jmap (pitch, 70.0f, 40.0f, 150.0f, 200.0f));
            break;
        case Shape::drum:
        case Shape::floorTom:
            if (slot.model.kind == Kind::simmons) { p.shape = Shape::hexPad; p.ry = p.rx * 0.42f; break; }
            if (electronic) { p.shape = Shape::ePad; p.ry = p.rx * 0.38f; break; }
            if (slot.model.kind == Kind::tom)
            {
                const float rx = juce::jlimit (78.0f, 150.0f, juce::jmap (pitch, 220.0f, 75.0f, 82.0f, 140.0f));
                const float k = rx / p.rx;
                p.rx = rx; p.ry *= k; p.depth = p.shape == Shape::floorTom ? juce::jmax (p.depth, rx * 1.3f) : rx * 0.85f;
            }
            else if (slot.model.kind == Kind::syndrum) { p.depth *= 0.35f; p.shell = juce::Colour (0xffe8e6e0); p.shellHi = juce::Colours::white; }
            else if (slot.model.kind == Kind::kick) { p.depth = p.rx * 0.7f; }
            break;
        case Shape::cymbal:
            if (electronic) { p.shape = Shape::ePad; p.ry = p.rx * 0.2f; p.rx *= 0.6f; break; }
            switch (slot.model.kind)
            {
                case Kind::splash:   p.rx = 90.0f; break;
                case Kind::china:    p.rx = 150.0f; p.dark = true; break;
                case Kind::ride:     p.rx = 200.0f; break;
                case Kind::rideBell: p.rx = 190.0f; break;
                case Kind::gong:     p.shape = Shape::gong; p.rx = p.ry = 150.0f; break;
                default:             p.rx = juce::jlimit (130.0f, 200.0f, 170.0f + (slot.model.ring - 1.5f) * 10.0f); break;
            }
            if (p.shape == Shape::cymbal) p.ry = p.rx * 0.17f;
            break;
        case Shape::hats:
            if (electronic) { p.shape = Shape::ePad; p.ry = p.rx * 0.2f; p.rx *= 0.6f; }
            break;
        case Shape::pad:
            if (slot.model.kind == Kind::cowbell && ! electronic)         p.shape = Shape::cowbell;
            else if (slot.model.kind == Kind::tambourine && ! electronic) p.shape = Shape::tambourine;
            else if (slot.model.kind == Kind::claps && ! electronic)      p.shape = Shape::claps;
            else if (slot.model.kind == Kind::simmons)                    { p.shape = Shape::hexPad; p.ry = p.rx * 0.9f; }
            else if (slot.model.kind == Kind::gong)                       { p.shape = Shape::gong; }
            else if (electronic)                                          p.shape = Shape::ePad;
            else if (isMembrane (slot.model.kind))                        { p.shape = Shape::drum; p.ry = p.rx * 0.36f; p.depth = p.rx * 0.8f; }
            else if (isMetal (slot.model.kind))                           { p.shape = Shape::cymbal; p.rx *= 1.4f; p.ry = p.rx * 0.17f; }
            break;
        default: break;
    }
}

void KitView::setSelected (int t)
{
    if (selected == t) return;
    selected = t;
    repaint();
}

void KitView::resized() {}

juce::AffineTransform KitView::toScreen() const
{
    const auto b = getLocalBounds().toFloat().reduced (10.0f);
    const float s = juce::jmin (b.getWidth() / vw, b.getHeight() / vh);
    return juce::AffineTransform::scale (s).translated (b.getCentreX() - vw * s * 0.5f, b.getCentreY() - vh * s * 0.5f);
}

//==============================================================================
void KitView::layoutPieces()
{
    pieces.clear();
    std::array<bool, kTracks> used {};
    auto take = [&] (Role r, int nth = 0)
    {
        for (int t = 0, seen = 0; t < kTracks; ++t)
            if (roles.role[(size_t) t] == r && ! used[(size_t) t])
            {
                if (seen++ < nth) continue;
                used[(size_t) t] = true;
                return t;
            }
        return -1;
    };
    auto add = [&] (Piece p) { if (p.track >= 0) { dress (p); pieces.push_back (p); } };
    auto cym = [] (int t, float x, float y, float rx, float tilt)
    {
        Piece p; p.track = t; p.shape = Shape::cymbal; p.c = { x, y }; p.rx = rx; p.ry = rx * 0.17f; p.tilt = tilt;
        return p;
    };

    // the cymbals, at the back
    const int crash1 = take (Role::crash), crash2 = take (Role::crash);
    int china = take (Role::china), splash = take (Role::splash);
    const int extraCrash = take (Role::crash);
    add (cym (crash1, 330.0f, 175.0f, 185.0f, -0.10f));
    int right = crash2;
    if (right < 0) { right = china >= 0 ? china : splash; if (right == china) china = -1; else if (right == splash) splash = -1; }
    add (cym (right, 1190.0f, 145.0f, 170.0f, 0.08f));
    add (cym (china, 790.0f, 100.0f, 140.0f, 0.02f));
    add (cym (splash >= 0 ? splash : extraCrash, 1000.0f, 82.0f, 85.0f, 0.06f));
    if (splash >= 0) add (cym (extraCrash, 560.0f, 95.0f, 120.0f, -0.05f));
    {
        int ride = take (Role::ride);
        const int bell = take (Role::rideBell);
        Piece p = cym (ride >= 0 ? ride : bell, 1310.0f, 330.0f, 190.0f, 0.12f);
        if (ride >= 0) p.bellTrack = bell;
        add (p);
    }

    // toms: high to low, the lowest a floor tom (with two or more)
    std::vector<int> toms;
    for (int r = 0; r < roles.toms; ++r) if (const int t = roles.tom (r); t >= 0) { toms.push_back (t); used[(size_t) t] = true; }
    int floorTom = -1;
    if (toms.size() >= 2) { floorTom = toms.back(); toms.pop_back(); }
    {
        const int nr = (int) toms.size();
        for (int i = 0; i < nr; ++i)
        {
            Piece p; p.track = toms[(size_t) i]; p.shape = Shape::drum;
            const float span = nr <= 1 ? 0.0f : juce::jmin (560.0f, 230.0f * (float) (nr - 1));
            const float x = 800.0f - span * 0.5f + (nr <= 1 ? 0.0f : span * (float) i / (float) (nr - 1));
            const float rx = juce::jmax (78.0f, 108.0f - 6.0f * (float) juce::jmax (0, nr - 2)) + 6.0f * (float) i;
            p.c = { x, 335.0f - (nr >= 3 && i > 0 && i < nr - 1 ? 18.0f : 0.0f) };
            p.rx = rx; p.ry = rx * 0.36f; p.depth = rx * 0.85f;
            add (p);
        }
    }
    if (floorTom >= 0)
    {
        Piece p; p.track = floorTom; p.shape = Shape::floorTom;
        p.c = { 1140.0f, 525.0f }; p.rx = 132.0f; p.ry = 48.0f; p.depth = 185.0f;
        add (p);
    }

    // hats: the bow plays the closed hat, the edge the open one, the pedal its chick
    {
        int hc = take (Role::hatClosed), ho = take (Role::hatOpen);
        const int hp = take (Role::hatPedal);
        Piece p; p.shape = Shape::hats; p.c = { 165.0f, 395.0f }; p.rx = 128.0f; p.ry = 24.0f;
        p.track = hc >= 0 ? hc : ho;
        p.edgeTrack = hc >= 0 ? ho : -1;
        p.bellTrack = hp;
        if (p.track < 0 && hp >= 0) { p.track = hp; p.bellTrack = -1; }
        add (p);
    }

    // snare (its rim the rimshot)
    {
        Piece p; p.shape = Shape::drum; p.c = { 455.0f, 510.0f }; p.rx = 118.0f; p.ry = 42.0f; p.depth = 62.0f;
        p.track = take (Role::snare);
        p.edgeTrack = take (Role::rimshot);
        if (p.track < 0) { p.track = p.edgeTrack; p.edgeTrack = -1; }
        add (p);
    }

    // kick, in front
    {
        Piece p; p.shape = Shape::kick; p.c = { 800.0f, 650.0f }; p.rx = p.ry = 180.0f;
        p.track = take (Role::kick);
        add (p);
    }

    // the rest: practice pads, bottom right, filling upward
    {
        int i = 0;
        for (int t = 0; t < kTracks; ++t)
        {
            if (used[(size_t) t]) continue;
            Piece p; p.track = t; p.shape = Shape::pad; p.rx = p.ry = 40.0f;
            // a column down the right (the extras rack), then a second beside it
            const int col = i / 5, row = i % 5;
            p.c = { 1545.0f - 100.0f * (float) col, 820.0f - 105.0f * (float) row };
            dress (p);
            pieces.push_back (p);
            ++i;
        }
    }
}

//==============================================================================
// A drum machine: its front panel (its own colours; no maker's marks)

void KitView::layoutMachine()
{
    const auto& kit = kitAt (engine.project.kit.load());
    const auto n = kit.name.toUpperCase();
    auto c = [] (juce::uint32 v) { return juce::Colour (v); };
    MachineStyle s;
    s.layout = Machine::keys;
    s.plate = c (0xff26272a); s.plateHi = c (0xff3c3d41); s.ink = c (0xffeeeeea); s.accent = c (0xffe0562a); s.keyInk = c (0xff1a1a1a);
    s.keys = { c (0xffc8362a), c (0xffe07a24), c (0xffe8c43a), c (0xffeee8d6) };
    if (n.contains ("909"))
    {
        s.plate = c (0xffc9cac6); s.plateHi = c (0xffe2e3df); s.ink = c (0xff222222); s.accent = c (0xffe8742a);
        s.keys = { c (0xffdcdcd8), c (0xffdcdcd8), c (0xffdcdcd8), c (0xffdcdcd8) };
    }
    else if (n.contains ("CR-78"))
    {
        s.layout = Machine::buttons; s.wood = true;
        s.plate = c (0xff1c1a18); s.plateHi = c (0xff2e2a26); s.ink = c (0xffe8dcc0); s.accent = c (0xffe89a2a);
        s.keys = { c (0xffece4cc), c (0xffece4cc), c (0xffd88a3a), c (0xffece4cc) };
    }
    else if (n.contains ("FULLER"))
    {
        s.plate = c (0xff232a1e); s.plateHi = c (0xff34402a); s.ink = c (0xffe6ead8); s.accent = Pequod::Colours::mustard;
        s.keys = { c (0xff6f8a42), c (0xff9fbf62), c (0xffc4d89a), c (0xffe6ead8) };
    }
    else if (n.contains ("LINN"))
    {
        s.layout = Machine::buttons; s.wood = true;
        s.plate = c (0xff1e1c1a); s.plateHi = c (0xff302c28); s.ink = c (0xffe0d6c0); s.accent = c (0xffc0392b);
        s.keys = { c (0xffd8ccb0), c (0xffd8ccb0), c (0xffd8ccb0), c (0xffd8ccb0) };
    }
    else if (n.contains ("LM-1"))
    {
        s.layout = Machine::buttons; s.wood = true;
        s.plate = c (0xff2a2622); s.plateHi = c (0xff3c3630); s.ink = c (0xffe8e0cc); s.accent = c (0xffd8a23a);
        s.keys = { c (0xff4a3a2a), c (0xffe0d4b8), c (0xff4a3a2a), c (0xffe0d4b8) };
    }
    else if (n.contains ("DMX"))
    {
        s.layout = Machine::buttons;
        s.plate = c (0xff2c3038); s.plateHi = c (0xff3e4450); s.ink = c (0xffe8ecf2); s.accent = c (0xff3a78c8);
        s.keys = { c (0xffeeeeee), c (0xffeeeeee), c (0xffeeeeee), c (0xffeeeeee) };
    }
    else if (n.contains ("SP-1200"))
    {
        s.layout = Machine::pads; s.lcd = true;
        s.plate = c (0xff8c8e90); s.plateHi = c (0xffa6a8aa); s.ink = c (0xff1c1c1e); s.accent = c (0xff2a6ad0);
        s.keys = { c (0xff3a3a3c), c (0xff3a3a3c), c (0xff3a3a3c), c (0xff3a3a3c) }; s.keyInk = c (0xffd8d8d8);
    }
    else if (n.contains ("MPC"))
    {
        s.layout = Machine::mpc; s.lcd = true;
        s.plate = c (0xffd8d4c8); s.plateHi = c (0xffe8e4d8); s.ink = c (0xff222222); s.accent = c (0xffc0392b);
        s.keys = { c (0xff4a4a4a), c (0xff4a4a4a), c (0xff4a4a4a), c (0xff4a4a4a) }; s.keyInk = c (0xffd0d0d0);
    }
    style = s;

    keys.clear();
    switch (s.layout)
    {
        case Machine::keys:
        {
            const float w = 1400.0f / (float) kTracks;
            for (int t = 0; t < kTracks; ++t)
                keys.push_back ({ t, { 100.0f + w * (float) t + 8.0f, 540.0f, w - 16.0f, 250.0f } });
            break;
        }
        case Machine::buttons:
        {
            const float w = 1400.0f / 6.0f;
            for (int t = 0; t < kTracks; ++t)
                keys.push_back ({ t, juce::Rectangle<float> (150.0f, 120.0f).withCentre ({ 100.0f + w * ((float) (t % 6) + 0.5f), t < 6 ? 440.0f : 660.0f }) });
            break;
        }
        case Machine::pads:
        {
            const float w = 1400.0f / 6.0f;
            for (int t = 0; t < kTracks; ++t)
                keys.push_back ({ t, juce::Rectangle<float> (175.0f, 160.0f).withCentre ({ 100.0f + w * ((float) (t % 6) + 0.5f), t < 6 ? 690.0f : 480.0f }) });
            break;
        }
        case Machine::mpc:
        {
            // a four by four: pad 1 bottom left
            for (int t = 0; t < 16; ++t)
            {
                const int col = t % 4, row = t / 4;
                keys.push_back ({ t < kTracks ? t : -1, { 830.0f + 160.0f * (float) col, 690.0f - 150.0f * (float) row, 140.0f, 130.0f } });
            }
            break;
        }
    }
}

void KitView::drawMachine (juce::Graphics& g) const
{
    const auto& kit = kitAt (engine.project.kit.load());
    const auto plate = juce::Rectangle<float> (40.0f, 50.0f, 1520.0f, 810.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (plate.translated (0.0f, 10.0f), 14.0f);
    if (style.wood)
    {
        for (auto cheek : { plate.withWidth (70.0f).translated (-30.0f, 0.0f), plate.withLeft (plate.getRight() - 40.0f).withWidth (70.0f) })
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a4024), cheek.getX(), 0.0f, juce::Colour (0xff3a2212), cheek.getRight(), 0.0f, false));
            g.fillRoundedRectangle (cheek, 10.0f);
        }
    }
    juce::ColourGradient pl (style.plateHi, 0.0f, plate.getY(), style.plate, 0.0f, plate.getBottom(), false);
    g.setGradientFill (pl);
    g.fillRoundedRectangle (plate, 12.0f);
    {
        // a few years of use (the panel's own)
        juce::Graphics::ScopedSaveState s (g);
        juce::Path pp; pp.addRoundedRectangle (plate, 12.0f);
        g.reduceClipRegion (pp);
        wear::apply (g, plate, (float) (kit.name.hashCode() & 0xff) / 256.0f, 1.3f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawRoundedRectangle (plate, 12.0f, 2.0f);
    for (auto pnt : { plate.getTopLeft() + juce::Point<float> (24.0f, 24.0f), plate.getTopRight() + juce::Point<float> (-24.0f, 24.0f),
                      plate.getBottomLeft() + juce::Point<float> (24.0f, -24.0f), plate.getBottomRight() + juce::Point<float> (-24.0f, -24.0f) })
        hw::screw (g, pnt, 9.0f, pnt.x * 0.013f + pnt.y * 0.007f);

    // the name, and what it is
    g.setColour (style.ink);
    g.setFont (heading (78.0f));
    g.drawText (kit.name, juce::Rectangle<float> (100.0f, 85.0f, 900.0f, 90.0f), juce::Justification::centredLeft);
    g.setColour (style.accent);
    g.fillRect (100.0f, 182.0f, 380.0f, 6.0f);
    g.setColour (style.ink.withAlpha (0.7f));
    g.setFont (body (24.0f));
    g.drawFittedText (kit.description, juce::Rectangle<float> (100.0f, 200.0f, 700.0f, 90.0f).toNearestInt(), juce::Justification::topLeft, 3, 0.9f);

    // its display (the sample machines) or a lamp
    if (style.lcd)
    {
        const auto lcd = style.layout == Machine::mpc ? juce::Rectangle<float> (100.0f, 340.0f, 620.0f, 220.0f) : juce::Rectangle<float> (1000.0f, 100.0f, 470.0f, 150.0f);
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRoundedRectangle (lcd.expanded (8.0f), 6.0f);
        g.setColour (juce::Colour (0xff9ab04a));
        g.fillRect (lcd);
        g.setColour (juce::Colour (0xff1f2a10));
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), lcd.getHeight() * 0.2f, juce::Font::bold)));
        auto lines = lcd.reduced (18.0f, 12.0f);
        g.drawText ("PAD " + juce::String (selected + 1) + "  " + engine.project.padName (selected), lines.removeFromTop (lcd.getHeight() * 0.3f), juce::Justification::centredLeft);
        g.drawText ("TEMPO " + juce::String (engine.getBpm(), 1), lines.removeFromTop (lcd.getHeight() * 0.3f), juce::Justification::centredLeft);
    }
    else
    {
        const auto lamp = juce::Point<float> (1450.0f, 120.0f);
        const bool lit = std::any_of (flash.begin(), flash.end(), [] (float f) { return f > 0.3f; });
        g.setColour (lit ? style.accent.brighter (0.4f) : style.accent.darker (0.7f));
        g.fillEllipse (lamp.x - 14.0f, lamp.y - 14.0f, 28.0f, 28.0f);
        g.setColour (style.ink.withAlpha (0.6f));
        g.setFont (heading (16.0f));
        g.drawText ("ACCENT", juce::Rectangle<float> (lamp.x - 70.0f, lamp.y + 18.0f, 140.0f, 22.0f), juce::Justification::centred);
    }

    // the voices: a key (or button, or pad) each, lit while it sounds
    for (const auto& k : keys)
    {
        const bool used = k.track >= 0;
        const float lit = used ? flash[(size_t) k.track] : 0.0f;
        const bool sel = used && k.track == selected;
        const auto col = style.keys[(size_t) (used ? (k.track / 3) % 4 : 0)];
        auto r = k.r;
        if (style.layout == Machine::keys && used)
        {
            // its name above, a lamp
            g.setColour (style.ink);
            g.setFont (heading (20.0f));
            g.drawFittedText (engine.project.padName (k.track), juce::Rectangle<float> (r.getX() - 6.0f, 420.0f, r.getWidth() + 12.0f, 56.0f).toNearestInt(), juce::Justification::centredBottom, 2, 0.7f);
            const auto led = juce::Point<float> (r.getCentreX(), 505.0f);
            g.setColour (lit > 0.05f ? style.accent.brighter (0.5f).withAlpha (0.5f + 0.5f * lit) : style.accent.darker (0.8f));
            g.fillEllipse (led.x - 9.0f, led.y - 9.0f, 18.0f, 18.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (r.translated (0.0f, 6.0f), 8.0f);
        juce::ColourGradient kg (used ? col.brighter (0.15f) : col.darker (0.4f), 0.0f, r.getY(), used ? col.darker (0.2f) : col.darker (0.6f), 0.0f, r.getBottom(), false);
        g.setGradientFill (kg);
        g.fillRoundedRectangle (r, style.layout == Machine::keys ? 6.0f : 12.0f);
        if (lit > 0.01f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.45f * lit));
            g.fillRoundedRectangle (r, 8.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawRoundedRectangle (r, 8.0f, 1.5f);
        if (used && style.layout != Machine::keys)
        {
            g.setColour (style.layout == Machine::buttons ? juce::Colour (0xff1a1a1a) : style.keyInk);
            g.setFont (heading (19.0f));
            g.drawFittedText (engine.project.padName (k.track), r.reduced (10.0f).toNearestInt(), juce::Justification::centredBottom, 2, 0.7f);
        }
        if (sel)
        {
            g.setColour (Pequod::Colours::mustard);
            g.drawRoundedRectangle (r.expanded (7.0f), 10.0f, 3.0f);
        }
        if (used && engine.getLearningPad() == k.track)
        {
            g.setColour (Pequod::Colours::mustard.withAlpha (0.5f + 0.5f * std::sin (pulse * 6.0f)));
            g.drawRoundedRectangle (r.expanded (12.0f), 12.0f, 4.0f);
        }
    }
}

//==============================================================================
float KitView::glowOf (const Piece& p) const
{
    float g = 0.0f;
    for (int t : { p.track, p.edgeTrack, p.bellTrack })
        if (juce::isPositiveAndBelow (t, kTracks)) g = juce::jmax (g, flash[(size_t) t]);
    return g;
}

bool KitView::isSelected (const Piece& p) const
{
    return selected == p.track || selected == p.edgeTrack || selected == p.bellTrack;
}

bool KitView::isLearning (const Piece& p) const
{
    const int l = engine.getLearningPad();
    return l >= 0 && (l == p.track || l == p.edgeTrack || l == p.bellTrack);
}

void KitView::paint (juce::Graphics& g)
{
    drawModulePanel (g, getLocalBounds().toFloat(), true);

    juce::Graphics::ScopedSaveState ss (g);
    const auto tf = toScreen();
    g.addTransform (tf);

    // the stage: a dark room, a rug under the kit
    {
        juce::ColourGradient wall (juce::Colour (0xff121412), 0.0f, 0.0f, juce::Colour (0xff1d201c), 0.0f, 620.0f, false);
        g.setGradientFill (wall);
        g.fillRoundedRectangle (juce::Rectangle<float> (-40.0f, -20.0f, vw + 80.0f, 640.0f), 6.0f);
        juce::ColourGradient fl (juce::Colour (0xff262420), 0.0f, 600.0f, juce::Colour (0xff181614), 0.0f, vh + 20.0f, false);
        g.setGradientFill (fl);
        g.fillRect (juce::Rectangle<float> (-40.0f, 600.0f, vw + 80.0f, 320.0f));
        juce::ColourGradient rug (juce::Colour (0xff3a2420), 800.0f, 790.0f, juce::Colour (0x003a2420), 800.0f + 760.0f, 790.0f, true);
        g.setGradientFill (rug);
        g.fillEllipse (60.0f, 680.0f, 1480.0f, 230.0f);
        // a light over the kit
        juce::ColourGradient spot (juce::Colours::white.withAlpha (0.05f), 800.0f, 380.0f, juce::Colours::transparentWhite, 800.0f + 700.0f, 380.0f, true);
        g.setGradientFill (spot);
        g.fillEllipse (100.0f, -200.0f, 1400.0f, 1100.0f);
    }

    if (machine)
    {
        drawMachine (g);
        return;
    }
    for (const auto& p : pieces) drawPiece (g, p);
    for (const auto& p : pieces) drawLabel (g, p);

    if (pieces.empty())
    {
        g.setColour (Pequod::Colours::textDim);
        g.setFont (body (28.0f));
        g.drawText ("No drums in this kit", juce::Rectangle<float> (0, 0, vw, vh), juce::Justification::centred);
    }
}

void KitView::drawPiece (juce::Graphics& g, const Piece& p) const
{
    const float glow = glowOf (p);
    const bool sel = isSelected (p);
    switch (p.shape)
    {
        case Shape::cymbal:
            drawStand (g, p.c, { p.c.x + (p.c.x < 800.0f ? -30.0f : 30.0f), floorY }, true);
            drawCymbal (g, p, glow, wobble[(size_t) p.track], sel, false);
            break;
        case Shape::hats:
        {
            drawStand (g, p.c, { p.c.x, floorY }, true);
            // the pedal
            g.setColour (juce::Colour (0xff2a2a2a));
            juce::Path ped;
            ped.addRoundedRectangle (p.c.x - 26.0f, floorY - 18.0f, 52.0f, 22.0f, 4.0f);
            g.fillPath (ped);
            g.setColour (juce::Colour (0xff8a8a86));
            g.strokePath (ped, juce::PathStrokeType (1.6f));
            if (p.bellTrack >= 0 && flash[(size_t) p.bellTrack] > 0.01f)
            {
                g.setColour (Pequod::Colours::mustard.withAlpha (flash[(size_t) p.bellTrack]));
                g.strokePath (ped, juce::PathStrokeType (4.0f));
            }
            drawCymbal (g, p, glow, juce::jmax (wobble[(size_t) p.track], p.edgeTrack >= 0 ? wobble[(size_t) p.edgeTrack] : 0.0f), sel, true);
            break;
        }
        case Shape::kick:     drawKick (g, p, glow, sel); break;
        case Shape::pad:      drawPad (g, p, glow, sel); break;
        case Shape::ePad:
        case Shape::eKick:
            if (p.shape == Shape::ePad && p.c.y < 700.0f) drawStand (g, p.c.translated (0.0f, p.ry), { p.c.x, floorY }, true);
            drawEPad (g, p, glow, sel);
            break;
        case Shape::hexPad:
            if (p.c.y < 700.0f) drawStand (g, p.c.translated (0.0f, p.ry), { p.c.x, floorY }, true);
            drawHexPad (g, p, glow, sel);
            break;
        case Shape::cowbell:    drawCowbell (g, p, glow, sel); break;
        case Shape::tambourine: drawTambourine (g, p, glow, wobble[(size_t) p.track], sel); break;
        case Shape::gong:       drawGong (g, p, glow, wobble[(size_t) p.track], sel); break;
        case Shape::claps:      drawClaps (g, p, glow, sel); break;
        case Shape::drum:
        case Shape::floorTom:
            if (p.shape == Shape::floorTom)
            {
                g.setColour (juce::Colour (0xff9a9a96));
                for (float dx : { -0.78f, 0.0f, 0.78f })
                    g.drawLine (p.c.x + dx * p.rx, p.c.y + p.depth * 0.4f, p.c.x + dx * p.rx * 1.12f, floorY, 4.0f);
            }
            else if (p.c.y > 450.0f)
                drawStand (g, { p.c.x, p.c.y + p.depth }, { p.c.x, floorY }, true);   // the snare's stand
            else
            {
                // rack toms: on arms off the kick
                g.setColour (juce::Colour (0xffa6a6a2));
                g.drawLine (p.c.x, p.c.y + p.depth * 0.6f, 800.0f + (p.c.x - 800.0f) * 0.25f, 470.0f, 7.0f);
            }
            drawDrum (g, p, glow, sel);
            break;
    }

    if (isLearning (p))
    {
        const float a = 0.5f + 0.5f * std::sin (pulse * 6.0f);
        g.setColour (Pequod::Colours::mustard.withAlpha (0.35f + 0.6f * a));
        const float r = juce::jmax (p.rx, p.ry) + 18.0f;
        g.drawEllipse (p.c.x - p.rx - 14.0f, p.c.y - r * 0.55f, (p.rx + 14.0f) * 2.0f, r * 1.1f, 4.0f);
    }
}

void KitView::drawStand (juce::Graphics& g, juce::Point<float> top, juce::Point<float> foot, bool tripod) const
{
    g.setColour (juce::Colour (0xff8e8e8a));
    g.drawLine (top.x, top.y, foot.x, foot.y - 40.0f, 5.0f);
    g.setColour (juce::Colour (0xffb8b8b4));
    g.drawLine (top.x - 1.5f, top.y, foot.x - 1.5f, foot.y - 40.0f, 1.2f);
    if (tripod)
    {
        g.setColour (juce::Colour (0xff7a7a76));
        for (float dx : { -48.0f, 0.0f, 48.0f })
            g.drawLine (foot.x, foot.y - 40.0f, foot.x + dx, foot.y + (dx == 0.0f ? -6.0f : 0.0f), 4.0f);
    }
}

void KitView::drawDrum (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    const float x0 = p.c.x - p.rx, x1 = p.c.x + p.rx, y0 = p.c.y, y1 = p.c.y + p.depth;
    // the shell: the front of a cylinder
    juce::Path sh;
    sh.startNewSubPath (x0, y0);
    sh.lineTo (x0, y1);
    sh.addCentredArc (p.c.x, y1, p.rx, p.ry, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
    sh.lineTo (x1, y0);
    sh.addCentredArc (p.c.x, y0, p.rx, p.ry, 0.0f, juce::MathConstants<float>::halfPi, -juce::MathConstants<float>::halfPi, false);
    sh.closeSubPath();
    juce::ColourGradient wood (p.shell.darker (0.6f), x0, 0.0f, p.shell.darker (0.6f), x1, 0.0f, false);
    wood.addColour (0.28, p.shellHi);
    wood.addColour (0.45, p.shell);
    wood.addColour (0.8, p.shell.darker (0.3f));
    g.setGradientFill (wood);
    g.fillPath (sh);

    // lugs
    g.setColour (p.hoop.darker (0.15f));
    for (float a : { -0.75f, -0.35f, 0.0f, 0.35f, 0.75f })
    {
        const float lx = p.c.x + a * p.rx;
        g.fillRoundedRectangle (lx - 4.0f, y0 + p.depth * 0.25f, 8.0f, juce::jmax (10.0f, p.depth * 0.5f), 3.0f);
    }
    // bottom p.hoop
    g.setColour (p.hoop.darker (0.3f));
    juce::Path bh;
    bh.addCentredArc (p.c.x, y1, p.rx, p.ry, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.strokePath (bh, juce::PathStrokeType (5.0f));

    // the head (coated: lit up when hit)
    const auto head = juce::Rectangle<float> (p.rx * 2.0f, p.ry * 2.0f).withCentre (p.c);
    juce::ColourGradient hd (juce::Colour (0xffeee8da), p.c.x - p.rx * 0.4f, p.c.y - p.ry, juce::Colour (0xffb9b2a2), p.c.x + p.rx, p.c.y + p.ry, false);
    g.setGradientFill (hd);
    g.fillEllipse (head);
    if (glow > 0.01f)
    {
        juce::ColourGradient lit (Pequod::Colours::mustard.brighter (0.6f).withAlpha (0.85f * glow), p.c.x, p.c.y, Pequod::Colours::mustard.withAlpha (0.0f), p.c.x + p.rx, p.c.y, true);
        g.setGradientFill (lit);
        g.fillEllipse (head);
    }
    // the rim (lit when the rim's sound plays)
    const bool rimLit = p.edgeTrack >= 0 && flash[(size_t) p.edgeTrack] > 0.01f;
    g.setColour (rimLit ? Pequod::Colours::mustard.interpolatedWith (p.hoop, 1.0f - flash[(size_t) p.edgeTrack]) : p.hoop);
    g.drawEllipse (head, 5.0f);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawEllipse (head.reduced (2.0f), 1.0f);

    if (p.kind == Kind::brush || p.kind == Kind::sweep)
    {
        // brushes resting across the head
        for (float side : { -1.0f, 1.0f })
        {
            const juce::Point<float> handle (p.c.x + side * p.rx * 1.25f, p.c.y - p.ry * 2.2f), tip (p.c.x + side * p.rx * 0.15f, p.c.y + p.ry * 0.2f);
            const auto from = handle + (tip - handle) * 0.55f;
            g.setColour (juce::Colour (0xffa07a48));                       // wooden handle
            g.drawLine ({ handle, from }, 10.0f);
            g.setColour (juce::Colour (0xff1a1a1a));                       // its rubber grip end
            g.drawLine ({ handle, handle + (tip - handle) * 0.12f }, 12.0f);
            g.setColour (juce::Colour (0xffe8e8e4));                       // the wire fan
            for (int k = -5; k <= 5; ++k)
                g.drawLine ({ from, tip + juce::Point<float> ((float) k * 7.0f * side, (float) k * 2.5f) }, 2.0f);
        }
    }
    if (sel)
    {
        g.setColour (Pequod::Colours::mustard);
        g.drawEllipse (head.expanded (7.0f), 2.5f);
    }
}

//==============================================================================
// Electronic pads (a drum machine's voice, a sample), Simmons hexagons, the percussion

void KitView::drawEPad (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    if (p.shape == Shape::eKick)
    {
        // a kick tower: an upright pad with a beater's target, on a pedal
        const auto body = juce::Rectangle<float> (p.rx * 1.1f, p.rx * 1.5f).withCentre (p.c.translated (0.0f, p.rx * 0.15f));
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRoundedRectangle (body, 14.0f);
        g.setColour (juce::Colour (0xff5a5a58));
        g.drawRoundedRectangle (body, 14.0f, 3.0f);
        const auto target = juce::Rectangle<float> (p.rx * 0.8f, p.rx * 0.8f).withCentre (body.getCentre().translated (0.0f, -p.rx * 0.1f));
        g.setColour (glow > 0.01f ? Pequod::Colours::mustard.withAlpha (0.35f + 0.65f * glow) : juce::Colour (0xff2c2c2c));
        g.fillEllipse (target);
        g.setColour (juce::Colour (0xff444442));
        g.drawEllipse (target, 2.0f);
        g.setColour (juce::Colour (0xff7a7a76));
        g.fillRoundedRectangle (body.getCentreX() - 40.0f, floorY - 22.0f, 80.0f, 22.0f, 4.0f);
        g.setColour (Pequod::Colours::textDim);
        g.setFont (heading (17.0f));
        g.drawText (p.madeBy, body.withTop (body.getBottom() - 44.0f), juce::Justification::centred);
        if (sel) { g.setColour (Pequod::Colours::mustard); g.drawRoundedRectangle (body.expanded (6.0f), 16.0f, 2.5f); }
        return;
    }
    // a rubber pad, seen from above, on its mount; its maker on a plate
    const auto e = juce::Rectangle<float> (p.rx * 2.0f, p.ry * 2.0f).withCentre (p.c);
    g.setColour (juce::Colour (0xff111111));
    g.fillEllipse (e.translated (0.0f, 10.0f));
    g.setColour (juce::Colour (0xff2a2a2a));
    g.fillEllipse (e);
    g.setColour (glow > 0.01f ? Pequod::Colours::mustard.withAlpha (0.3f + 0.7f * glow) : juce::Colour (0xff3a3a38));
    g.fillEllipse (e.reduced (p.rx * 0.12f, p.ry * 0.12f));
    g.setColour (juce::Colour (0xff6a6a66));
    g.drawEllipse (e, 2.0f);
    g.setColour (juce::Colour (0xffc8c8c4));
    g.setFont (heading (juce::jlimit (11.0f, 16.0f, p.rx * 0.16f)));
    g.drawFittedText (p.madeBy, juce::Rectangle<float> (p.rx * 1.6f, 22.0f).withCentre (p.c.translated (0.0f, p.ry + 14.0f)).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    if (sel) { g.setColour (Pequod::Colours::mustard); g.drawEllipse (e.expanded (6.0f), 2.5f); }
}

void KitView::drawHexPad (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    // the Simmons hexagon: seen at an angle, in the kit's finish
    juce::Path hex, side;
    for (int k = 0; k < 6; ++k)
    {
        const float a = juce::MathConstants<float>::pi / 6.0f + (float) k * juce::MathConstants<float>::pi / 3.0f;
        const juce::Point<float> pt (p.c.x + std::cos (a) * p.rx, p.c.y + std::sin (a) * p.ry * 1.15f);
        if (k == 0) hex.startNewSubPath (pt); else hex.lineTo (pt);
    }
    hex.closeSubPath();
    g.setColour (p.shell.darker (0.6f));
    g.fillPath (hex, juce::AffineTransform::translation (0.0f, 22.0f));
    juce::ColourGradient top (p.shellHi, p.c.x - p.rx, p.c.y - p.ry, p.shell, p.c.x + p.rx, p.c.y + p.ry, false);
    g.setGradientFill (top);
    g.fillPath (hex);
    if (glow > 0.01f) { g.setColour (Pequod::Colours::mustard.brighter (0.5f).withAlpha (0.7f * glow)); g.fillPath (hex); }
    g.setColour (juce::Colour (0xff1a1a1a));
    g.strokePath (hex, juce::PathStrokeType (3.0f));
    if (sel) { g.setColour (Pequod::Colours::mustard); g.strokePath (hex, juce::PathStrokeType (2.5f), juce::AffineTransform::scale (1.08f, 1.12f, p.c.x, p.c.y)); }
}

void KitView::drawCowbell (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    const float w = p.rx * 1.3f, h = p.rx * 1.6f;
    juce::Path bell;
    bell.startNewSubPath (p.c.x - w * 0.28f, p.c.y - h * 0.5f);
    bell.lineTo (p.c.x + w * 0.28f, p.c.y - h * 0.5f);
    bell.lineTo (p.c.x + w * 0.5f, p.c.y + h * 0.5f);
    bell.lineTo (p.c.x - w * 0.5f, p.c.y + h * 0.5f);
    bell.closeSubPath();
    juce::ColourGradient metal (juce::Colour (0xff5a5a58), p.c.x - w, 0.0f, juce::Colour (0xff1c1c1c), p.c.x + w, 0.0f, false);
    metal.addColour (0.35, juce::Colour (0xff8a8a86));
    g.setGradientFill (metal);
    g.fillPath (bell);
    if (glow > 0.01f) { g.setColour (Pequod::Colours::mustard.withAlpha (0.6f * glow)); g.fillPath (bell); }
    g.setColour (juce::Colour (0xff0c0c0c));
    g.fillEllipse (p.c.x - w * 0.46f, p.c.y + h * 0.5f - 8.0f, w * 0.92f, 14.0f);
    g.setColour (juce::Colour (0xffa0a09c));
    g.fillRect (p.c.x - 4.0f, p.c.y - h * 0.5f - 16.0f, 8.0f, 16.0f);
    if (sel) { g.setColour (Pequod::Colours::mustard); g.strokePath (bell, juce::PathStrokeType (2.5f)); }
}

void KitView::drawTambourine (juce::Graphics& g, const Piece& p, float glow, float wob, bool sel) const
{
    const float t = (float) juce::Time::getMillisecondCounterHiRes() * 0.03f;
    const auto e = juce::Rectangle<float> (p.rx * 2.0f, p.ry * 2.0f).withCentre (p.c.translated (wob * 3.0f * std::sin (t), 0.0f));
    g.setColour (juce::Colour (0xff8a5a2a));
    g.drawEllipse (e, 12.0f);
    g.setColour (juce::Colour (0xffe8e2d4).withAlpha (0.9f));
    g.fillEllipse (e.reduced (6.0f));
    if (glow > 0.01f) { g.setColour (Pequod::Colours::mustard.withAlpha (0.6f * glow)); g.fillEllipse (e.reduced (6.0f)); }
    for (int k = 0; k < 5; ++k)
    {
        const float a = juce::MathConstants<float>::twoPi * ((float) k + 0.5f) / 5.0f;
        const auto c = e.getCentre() + juce::Point<float> (std::cos (a) * p.rx, std::sin (a) * p.ry);
        g.setColour (juce::Colour (0xffd4d4d0));
        g.fillEllipse (c.x - 8.0f, c.y - 5.0f, 16.0f, 10.0f);
        g.setColour (juce::Colour (0xff6a6a66));
        g.drawEllipse (c.x - 8.0f, c.y - 5.0f, 16.0f, 10.0f, 1.0f);
    }
    if (sel) { g.setColour (Pequod::Colours::mustard); g.drawEllipse (e.expanded (10.0f), 2.5f); }
}

void KitView::drawGong (juce::Graphics& g, const Piece& p, float glow, float wob, bool sel) const
{
    // face on, hanging in its frame
    const float t = (float) juce::Time::getMillisecondCounterHiRes() * 0.012f;
    const float r = p.rx;
    g.setColour (juce::Colour (0xff3a2a1a));
    g.drawLine (p.c.x - r - 30.0f, p.c.y - r - 30.0f, p.c.x + r + 30.0f, p.c.y - r - 30.0f, 10.0f);
    for (float sx : { -1.0f, 1.0f }) g.drawLine (p.c.x + sx * (r + 30.0f), p.c.y - r - 30.0f, p.c.x + sx * (r + 30.0f), floorY, 9.0f);
    g.setColour (juce::Colour (0xff8a8a86));
    g.drawLine (p.c.x - r * 0.3f, p.c.y - r - 30.0f, p.c.x - r * 0.3f, p.c.y - r * 0.9f, 2.0f);
    g.drawLine (p.c.x + r * 0.3f, p.c.y - r - 30.0f, p.c.x + r * 0.3f, p.c.y - r * 0.9f, 2.0f);
    const auto e = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p.c.translated (wob * 2.0f * std::sin (t), 0.0f));
    juce::ColourGradient bronze (juce::Colour (0xffd8a85a), e.getCentreX(), e.getCentreY(), juce::Colour (0xff6a4a1e), e.getRight(), e.getCentreY(), true);
    g.setGradientFill (bronze);
    g.fillEllipse (e);
    g.setColour (juce::Colour (0x40000000));
    for (float k = 0.3f; k < 0.95f; k += 0.15f) g.drawEllipse (e.withSizeKeepingCentre (e.getWidth() * k, e.getHeight() * k), 1.0f);
    g.setColour (juce::Colour (0xffe0b870));
    g.fillEllipse (e.withSizeKeepingCentre (r * 0.4f, r * 0.4f));
    if (glow > 0.01f) { g.setColour (Pequod::Colours::mustard.brighter (0.5f).withAlpha (0.5f * glow)); g.fillEllipse (e); }
    if (sel) { g.setColour (Pequod::Colours::mustard); g.drawEllipse (e.expanded (6.0f), 2.5f); }
}

void KitView::drawClaps (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    // two hands, about to meet
    for (float side : { -1.0f, 1.0f })
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (side * 0.35f, p.c.x, p.c.y));
        const auto palm = juce::Rectangle<float> (p.rx * 0.55f, p.rx * 0.8f).withCentre (p.c.translated (side * p.rx * 0.32f, 0.0f));
        g.setColour (glow > 0.01f ? juce::Colour (0xffd9b08c).interpolatedWith (Pequod::Colours::mustard, glow) : juce::Colour (0xffd9b08c));
        g.fillRoundedRectangle (palm, p.rx * 0.2f);
        g.setColour (juce::Colour (0xff8a6a50));
        g.drawRoundedRectangle (palm, p.rx * 0.2f, 1.5f);
    }
    if (sel) { g.setColour (Pequod::Colours::mustard); g.drawEllipse (juce::Rectangle<float> (p.rx * 2.2f, p.rx * 2.0f).withCentre (p.c), 2.5f); }
}

void KitView::drawKick (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    const float r = p.rx;
    // spurs
    g.setColour (juce::Colour (0xff8e8e8a));
    g.drawLine (p.c.x - r * 0.8f, p.c.y + r * 0.5f, p.c.x - r * 1.12f, floorY, 4.0f);
    g.drawLine (p.c.x + r * 0.8f, p.c.y + r * 0.5f, p.c.x + r * 1.12f, floorY, 4.0f);

    // wooden p.hoop in the kit's finish
    const auto outer = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p.c);
    juce::ColourGradient wood (p.shellHi, p.c.x - r, p.c.y - r, p.shell.darker (0.5f), p.c.x + r, p.c.y + r, false);
    g.setGradientFill (wood);
    g.fillEllipse (outer);
    // claws
    g.setColour (p.hoop);
    for (int i = 0; i < 10; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / 10.0f + 0.3f;
        const auto c = p.c + juce::Point<float> (std::cos (a), std::sin (a)) * (r - 6.0f);
        g.fillEllipse (c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f);
    }
    // the front head: black, a port, the maker's name
    const auto headR = outer.reduced (20.0f);
    juce::ColourGradient hd (juce::Colour (0xff2a2a2a), p.c.x - r * 0.4f, p.c.y - r * 0.6f, juce::Colour (0xff0e0e0e), p.c.x + r * 0.6f, p.c.y + r, false);
    g.setGradientFill (hd);
    g.fillEllipse (headR);
    if (glow > 0.01f)
    {
        juce::ColourGradient lit (Pequod::Colours::mustard.withAlpha (0.55f * glow), p.c.x, p.c.y, Pequod::Colours::mustard.withAlpha (0.0f), p.c.x + r, p.c.y, true);
        g.setGradientFill (lit);
        g.fillEllipse (headR);
    }
    g.setColour (juce::Colour (0xff050505));
    g.fillEllipse (p.c.x + r * 0.32f - 22.0f, p.c.y + r * 0.3f - 22.0f, 44.0f, 44.0f);
    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawEllipse (p.c.x + r * 0.32f - 22.0f, p.c.y + r * 0.3f - 22.0f, 44.0f, 44.0f, 3.0f);
    g.setColour (Pequod::Colours::text.withAlpha (0.85f));
    g.setFont (heading (40.0f));
    g.drawText ("FULLER", juce::Rectangle<float> (r * 1.6f, 50.0f).withCentre (p.c.translated (0.0f, -r * 0.22f)), juce::Justification::centred);
    g.setColour (p.hoop.darker (0.2f));
    g.drawEllipse (outer.reduced (3.0f), 3.0f);
    if (sel)
    {
        g.setColour (Pequod::Colours::mustard);
        g.drawEllipse (outer.expanded (6.0f), 2.5f);
    }
}

void KitView::drawCymbal (juce::Graphics& g, const Piece& p, float glow, float wob, bool sel, bool hats) const
{
    const float t = (float) juce::Time::getMillisecondCounterHiRes() * 0.025f;
    auto one = [&] (juce::Point<float> c, float tiltExtra, float lit, bool bottom)
    {
        juce::Graphics::ScopedSaveState s (g);
        const float ry = p.ry * (1.0f + 0.35f * wob * std::sin (t));
        g.addTransform (juce::AffineTransform::rotation (p.tilt + tiltExtra + 0.05f * wob * std::sin (t * 0.7f), c.x, c.y));
        const auto e = juce::Rectangle<float> (p.rx * 2.0f, ry * 2.0f).withCentre (c);
        juce::ColourGradient brass (p.dark ? juce::Colour (0xffb08a48) : juce::Colour (0xffe6c46a), c.x - p.rx * 0.3f, c.y - ry,
                                    p.dark ? juce::Colour (0xff4a3a1c) : juce::Colour (0xff8a6a26), c.x + p.rx, c.y + ry, false);
        brass.addColour (0.5, p.dark ? juce::Colour (0xff7a5e2e) : juce::Colour (0xffc59a3e));
        if (bottom) brass.multiplyOpacity (0.85f);
        g.setGradientFill (brass);
        g.fillEllipse (e);
        // lathing
        g.setColour (juce::Colour (0x30000000));
        for (float k = 0.25f; k < 0.95f; k += 0.12f)
            g.drawEllipse (e.withSizeKeepingCentre (e.getWidth() * k, e.getHeight() * k), 0.8f);
        // bell
        g.setColour (juce::Colour (0xffd8b458));
        g.fillEllipse (e.withSizeKeepingCentre (p.rx * 0.32f, ry * 0.9f).translated (0.0f, -ry * 0.25f));
        g.setColour (juce::Colour (0xff6a4f1a));
        g.drawEllipse (e, 1.5f);
        if (p.dark)       // a china's turned-up edge
        {
            g.setColour (juce::Colour (0xff3a2c12));
            g.drawEllipse (e.reduced (p.rx * 0.08f, ry * 0.08f), 3.0f);
        }
        if (lit > 0.01f)
        {
            g.setColour (Pequod::Colours::mustard.brighter (0.5f).withAlpha (0.6f * lit));
            g.fillEllipse (e);
        }
        if (sel && ! bottom)
        {
            g.setColour (Pequod::Colours::mustard);
            g.drawEllipse (e.expanded (7.0f), 2.5f);
        }
    };

    if (hats)
    {
        // the hats open as far as the pedal says (half closed with no pedal yet)
        const float open = engine.hasHatPedal() ? engine.getHatOpenness() : 0.35f;
        const float gap = 4.0f + 26.0f * open;
        one (p.c.translated (0.0f, gap), 0.0f, glow * 0.6f, true);
        one (p.c, 0.0f, glow, false);
        // the clutch rod
        g.setColour (juce::Colour (0xffb8b8b4));
        g.drawLine (p.c.x, p.c.y - 40.0f, p.c.x, p.c.y, 3.0f);
    }
    else
        one (p.c, 0.0f, glow, false);
}

void KitView::drawPad (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    const auto e = juce::Rectangle<float> (p.rx * 2.0f, p.ry * 2.0f).withCentre (p.c);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (e.translated (0.0f, 4.0f));
    juce::ColourGradient body (juce::Colour (0xff4a4a48), p.c.x, p.c.y - p.ry, juce::Colour (0xff222220), p.c.x, p.c.y + p.ry, false);
    g.setGradientFill (body);
    g.fillEllipse (e);
    g.setColour (glow > 0.01f ? Pequod::Colours::mustard.withAlpha (0.4f + 0.6f * glow) : juce::Colour (0xff2e2e2c));
    g.fillEllipse (e.reduced (8.0f));
    g.setColour (sel ? Pequod::Colours::mustard : juce::Colour (0xff6a6a66));
    g.drawEllipse (e, sel ? 3.0f : 1.5f);
}

void KitView::drawLabel (juce::Graphics& g, const Piece& p) const
{
    juce::Rectangle<float> r;
    switch (p.shape)
    {
        case Shape::cymbal:  r = { p.c.x - 120.0f, p.c.y - p.ry - 40.0f, 240.0f, 30.0f }; break;
        case Shape::hats:    r = { p.c.x - 120.0f, p.c.y - p.ry - 62.0f, 240.0f, 30.0f }; break;
        case Shape::kick:    r = { p.c.x - 120.0f, p.c.y + p.ry + 6.0f, 240.0f, 30.0f }; break;
        case Shape::pad:     r = { p.c.x - 60.0f, p.c.y + p.ry + 2.0f, 120.0f, 26.0f }; break;
        case Shape::eKick:   r = { p.c.x - 120.0f, p.c.y + p.rx * 0.95f, 240.0f, 30.0f }; break;
        case Shape::gong:    r = { p.c.x - 120.0f, p.c.y - p.ry - 74.0f, 240.0f, 30.0f }; break;
        case Shape::cowbell: r = { p.c.x - 70.0f, p.c.y + p.rx * 0.8f + 6.0f, 140.0f, 26.0f }; break;
        case Shape::ePad:
        case Shape::hexPad:
        case Shape::tambourine:
        case Shape::claps:   r = { p.c.x - 90.0f, p.c.y + p.ry * (p.shape == Shape::ePad ? 1.0f : 1.2f) + (p.shape == Shape::ePad ? 28.0f : 26.0f), 180.0f, 26.0f }; break;
        default:
            r = p.shape == Shape::drum && p.c.y < 450.0f ? juce::Rectangle<float> (p.c.x - 120.0f, p.c.y - p.ry - 38.0f, 240.0f, 30.0f)     // rack toms: above
                                                          : juce::Rectangle<float> (p.c.x - 120.0f, p.c.y + p.depth + p.ry + 4.0f, 240.0f, 30.0f);
            break;
    }
    const bool sel = isSelected (p);
    const auto name = p.shape == Shape::hats && p.edgeTrack >= 0 ? juce::String ("HI-HAT") : engine.project.padName (p.track);
    g.setFont (heading (p.shape == Shape::pad ? 19.0f : 22.0f));
    const float w = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 18.0f);
    const auto box = r.withSizeKeepingCentre (w, r.getHeight() - 4.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (sel ? Pequod::Colours::mustard : Pequod::Colours::text.withAlpha (0.8f));
    g.drawFittedText (name, box.toNearestInt(), juce::Justification::centred, 1, 0.8f);
}

//==============================================================================
int KitView::hitTest (juce::Point<float> screen, float& velocity, juce::String* what) const
{
    const auto v = screen.transformedBy (toScreen().inverted());
    auto describe = [&] (int t, const char* part)
    {
        if (what != nullptr && t >= 0)
            *what = engine.project.padName (t) + (part != nullptr ? juce::String (" (") + part + ")" : juce::String())
                  + "   " + padNotesText (engine.project, t);
        return t;
    };
    if (machine)
    {
        for (const auto& k : keys)
            if (k.track >= 0 && k.r.contains (v))
            {
                // keys: harder towards the front; pads: harder in the middle
                velocity = style.layout == Machine::keys ? juce::jmap ((v.y - k.r.getY()) / k.r.getHeight(), 0.55f, 1.0f)
                         : 1.0f - 0.4f * juce::jmin (1.0f, v.getDistanceFrom (k.r.getCentre()) / (k.r.getWidth() * 0.6f));
                return describe (k.track, nullptr);
            }
        return -1;
    }
    for (auto it = pieces.rbegin(); it != pieces.rend(); ++it)
    {
        const auto& p = *it;
        switch (p.shape)
        {
            case Shape::kick:
            {
                const float d = v.getDistanceFrom (p.c) / p.rx;
                if (d <= 1.0f) { velocity = 1.0f - 0.5f * d; return describe (p.track, nullptr); }
                break;
            }
            case Shape::pad:
            case Shape::gong:
            case Shape::claps:
            {
                const float d = v.getDistanceFrom (p.c) / p.rx;
                if (d <= 1.0f) { velocity = 1.0f - 0.4f * d; return describe (p.track, nullptr); }
                break;
            }
            case Shape::ePad:
            case Shape::hexPad:
            case Shape::tambourine:
            {
                const float d = ellipseDistance (v, p.c, p.rx, p.ry * 1.2f + 8.0f);
                if (d <= 1.0f) { velocity = 1.0f - 0.45f * d; return describe (p.track, nullptr); }
                break;
            }
            case Shape::eKick:
                if (juce::Rectangle<float> (p.rx * 1.1f, p.rx * 1.5f).withCentre (p.c.translated (0.0f, p.rx * 0.15f)).contains (v))
                {
                    velocity = 1.0f - 0.5f * juce::jmin (1.0f, v.getDistanceFrom (p.c) / p.rx);
                    return describe (p.track, nullptr);
                }
                break;
            case Shape::cowbell:
                if (juce::Rectangle<float> (p.rx * 1.3f, p.rx * 1.6f).withCentre (p.c).contains (v)) { velocity = 0.85f; return describe (p.track, nullptr); }
                break;
            case Shape::drum:
            case Shape::floorTom:
            {
                const float d = ellipseDistance (v, p.c, p.rx, p.ry);
                if (d <= 1.08f)
                {
                    velocity = juce::jlimit (0.3f, 1.0f, 1.0f - 0.55f * d);
                    if (d > 0.8f && p.edgeTrack >= 0) { velocity = 0.9f; return describe (p.edgeTrack, "rim"); }
                    return describe (p.track, nullptr);
                }
                if (std::abs (v.x - p.c.x) < p.rx && v.y > p.c.y && v.y < p.c.y + p.depth)
                {
                    velocity = 0.6f;
                    return describe (p.edgeTrack >= 0 ? p.edgeTrack : p.track, p.edgeTrack >= 0 ? "rim" : nullptr);
                }
                break;
            }
            case Shape::hats:
            {
                if (p.bellTrack >= 0 && juce::Rectangle<float> (p.c.x - 40.0f, floorY - 30.0f, 80.0f, 40.0f).contains (v))
                {
                    velocity = 0.7f;
                    return describe (p.bellTrack, "pedal");
                }
                const float d = ellipseDistance (v, p.c, p.rx, p.ry * 1.8f + 14.0f);
                if (d <= 1.0f)
                {
                    velocity = 0.55f + 0.45f * d;
                    if (d > 0.62f && p.edgeTrack >= 0) return describe (p.edgeTrack, "edge");
                    return describe (p.track, nullptr);
                }
                break;
            }
            case Shape::cymbal:
            {
                const float d = ellipseDistance (v, p.c, p.rx, p.ry * 1.6f + 10.0f, p.tilt);
                if (d <= 1.0f)
                {
                    if (d < 0.2f && p.bellTrack >= 0) { velocity = 0.8f; return describe (p.bellTrack, "bell"); }
                    velocity = 0.55f + 0.45f * d;
                    return describe (p.track, nullptr);
                }
                break;
            }
        }
    }
    return -1;
}

void KitView::mouseDown (const juce::MouseEvent& e)
{
    float vel = 0.8f;
    const int t = hitTest (e.position, vel);
    if (t < 0) return;
    selected = t;
    if (onSelect) onSelect (t);
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addSectionHeader (engine.project.padName (t) + ": " + padNotesText (engine.project, t));
        m.addItem (1, "Learn an e-kit pad: hit it next");
        m.addItem (2, "Clear its e-kit notes");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, t] (int r)
        {
            if (r == 1 && onLearn) onLearn (t);
            if (r == 2 && onClearNotes) onClearNotes (t);
        });
        repaint();
        return;
    }
    engine.audition (t, vel);
    repaint();
}

void KitView::mouseMove (const juce::MouseEvent& e)
{
    float vel = 0.0f;
    juce::String what;
    const int t = hitTest (e.position, vel, &what);
    if (t != hover)
    {
        hover = t;
        setTooltip (t >= 0 ? what + "\nClick to play (harder in the middle); right-click to learn an e-kit pad" : juce::String());
        setMouseCursor (t >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
}

void KitView::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
}

void KitView::timerCallback()
{
    bool dirty = false;
    for (int t = 0; t < kTracks; ++t)
    {
        const float h = engine.popKitHit (t);
        auto& f = flash[(size_t) t];
        auto& w = wobble[(size_t) t];
        if (h > 0.0f) { f = juce::jmax (f, 0.35f + 0.65f * h); w = juce::jmax (w, h); dirty = true; }
        else if (f > 0.0f || w > 0.0f)
        {
            f = f < 0.02f ? 0.0f : f * 0.84f;
            w = w < 0.02f ? 0.0f : w * 0.93f;
            dirty = true;
        }
    }
    static float lastOpen = -1.0f;
    const float open = engine.getHatOpenness();
    if (open != lastOpen) { lastOpen = open; dirty = true; }
    if (engine.getLearningPad() >= 0) { pulse += 0.04f; dirty = true; }
    if (dirty && isShowing()) repaint();
}

} // namespace thoreau
