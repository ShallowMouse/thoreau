#include "KitView.h"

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
    const auto f = finishFor (kitAt (engine.project.kit.load()));
    shell = f.shell; shellHi = f.hi; hoop = f.hoop;
    layoutPieces();
    repaint();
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
    auto add = [&] (Piece p) { if (p.track >= 0) pieces.push_back (p); };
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
            pieces.push_back (p);
            ++i;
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
    juce::ColourGradient wood (shell.darker (0.6f), x0, 0.0f, shell.darker (0.6f), x1, 0.0f, false);
    wood.addColour (0.28, shellHi);
    wood.addColour (0.45, shell);
    wood.addColour (0.8, shell.darker (0.3f));
    g.setGradientFill (wood);
    g.fillPath (sh);

    // lugs
    g.setColour (hoop.darker (0.15f));
    for (float a : { -0.75f, -0.35f, 0.0f, 0.35f, 0.75f })
    {
        const float lx = p.c.x + a * p.rx;
        g.fillRoundedRectangle (lx - 4.0f, y0 + p.depth * 0.25f, 8.0f, juce::jmax (10.0f, p.depth * 0.5f), 3.0f);
    }
    // bottom hoop
    g.setColour (hoop.darker (0.3f));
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
    g.setColour (rimLit ? Pequod::Colours::mustard.interpolatedWith (hoop, 1.0f - flash[(size_t) p.edgeTrack]) : hoop);
    g.drawEllipse (head, 5.0f);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawEllipse (head.reduced (2.0f), 1.0f);

    if (sel)
    {
        g.setColour (Pequod::Colours::mustard);
        g.drawEllipse (head.expanded (7.0f), 2.5f);
    }
}

void KitView::drawKick (juce::Graphics& g, const Piece& p, float glow, bool sel) const
{
    const float r = p.rx;
    // spurs
    g.setColour (juce::Colour (0xff8e8e8a));
    g.drawLine (p.c.x - r * 0.8f, p.c.y + r * 0.5f, p.c.x - r * 1.12f, floorY, 4.0f);
    g.drawLine (p.c.x + r * 0.8f, p.c.y + r * 0.5f, p.c.x + r * 1.12f, floorY, 4.0f);

    // wooden hoop in the kit's finish
    const auto outer = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p.c);
    juce::ColourGradient wood (shellHi, p.c.x - r, p.c.y - r, shell.darker (0.5f), p.c.x + r, p.c.y + r, false);
    g.setGradientFill (wood);
    g.fillEllipse (outer);
    // claws
    g.setColour (hoop);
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
    g.setColour (hoop.darker (0.2f));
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
        juce::ColourGradient brass (juce::Colour (0xffe6c46a), c.x - p.rx * 0.3f, c.y - ry, juce::Colour (0xff8a6a26), c.x + p.rx, c.y + ry, false);
        brass.addColour (0.5, juce::Colour (0xffc59a3e));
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
            {
                const float d = v.getDistanceFrom (p.c) / p.rx;
                if (d <= 1.0f) { velocity = 1.0f - 0.4f * d; return describe (p.track, nullptr); }
                break;
            }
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
