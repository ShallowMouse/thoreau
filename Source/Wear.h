#pragma once

#include <juce_graphics/juce_graphics.h>

/*  Lightly used: what a few years in a studio leave on a front panel - faint smudges where hands
    rest, a little polish where they don't, the odd hairline scratch and ding, a bit of dust - and
    brushed metal's grain. Each is a tile made once and laid over a panel at 1:1 on whole pixels
    (the fast way: no resampling, a single fill; on the graphics card, a texture), offset by a seed
    so no two units wear the same.

    (The same file in each part of the suite: keep the copies identical.) */

namespace wear
{
    constexpr int tileSize = 512;

    inline const juce::Image& tile()
    {
        static const juce::Image im = []
        {
            juce::Image t (juce::Image::ARGB, tileSize, tileSize, true);
            juce::Graphics g (t);
            juce::Random rng (0x0b5e55);
            const float S = (float) tileSize;
            // (each mark drawn again a tile over where it crosses an edge: the tile repeats seamlessly)
            auto wrapped = [&] (juce::Rectangle<float> r, auto&& draw)
            {
                for (float dx : { -S, 0.0f, S })
                    for (float dy : { -S, 0.0f, S })
                        if (r.translated (dx, dy).intersects (juce::Rectangle<float> (0.0f, 0.0f, S, S))) draw (dx, dy);
            };
            // smudges: where hands rest, a little darker
            for (int i = 0; i < 16; ++i)
            {
                const juce::Point<float> c (rng.nextFloat() * S, rng.nextFloat() * S);
                const float rad = 30.0f + rng.nextFloat() * 70.0f, a = 0.010f + rng.nextFloat() * 0.012f;
                wrapped (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c), [&] (float dx, float dy)
                {
                    const auto cc = c.translated (dx, dy);
                    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (a), cc.x, cc.y, juce::Colours::black.withAlpha (0.0f), cc.x + rad, cc.y, true));
                    g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 1.4f).withCentre (cc));
                });
            }
            // polish: where they're rubbed, a little lighter
            for (int i = 0; i < 9; ++i)
            {
                const juce::Point<float> c (rng.nextFloat() * S, rng.nextFloat() * S);
                const float rad = 20.0f + rng.nextFloat() * 45.0f, a = 0.008f + rng.nextFloat() * 0.008f;
                wrapped (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c), [&] (float dx, float dy)
                {
                    const auto cc = c.translated (dx, dy);
                    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (a), cc.x, cc.y, juce::Colours::white.withAlpha (0.0f), cc.x + rad, cc.y, true));
                    g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (cc));
                });
            }
            // hairline scratches
            for (int i = 0; i < 24; ++i)
            {
                const juce::Point<float> a (rng.nextFloat() * S, rng.nextFloat() * S);
                const float len = 8.0f + rng.nextFloat() * 42.0f, ang = rng.nextFloat() * juce::MathConstants<float>::twoPi;
                const auto b = a + juce::Point<float> (std::cos (ang), std::sin (ang)) * len;
                const auto mid = (a + b) * 0.5f + juce::Point<float> (-std::sin (ang), std::cos (ang)) * (rng.nextFloat() - 0.5f) * len * 0.3f;
                const float alpha = 0.04f + rng.nextFloat() * 0.06f;
                wrapped (juce::Rectangle<float> (a, b).expanded (len), [&] (float dx, float dy)
                {
                    juce::Path p;
                    p.startNewSubPath (a.translated (dx, dy));
                    p.quadraticTo (mid.translated (dx, dy), b.translated (dx, dy));
                    g.setColour (juce::Colours::white.withAlpha (alpha));
                    g.strokePath (p, juce::PathStrokeType (0.7f));
                    g.setColour (juce::Colours::black.withAlpha (alpha * 0.6f));
                    g.strokePath (p, juce::PathStrokeType (0.6f), juce::AffineTransform::translation (0.6f, 0.6f));
                });
            }
            // dings
            for (int i = 0; i < 6; ++i)
            {
                const juce::Point<float> c (rng.nextFloat() * (S - 8.0f) + 4.0f, rng.nextFloat() * (S - 8.0f) + 4.0f);
                const float s = 1.2f + rng.nextFloat() * 1.2f;
                g.setColour (juce::Colours::black.withAlpha (0.16f));
                g.fillEllipse (juce::Rectangle<float> (s * 2.0f, s * 2.0f).withCentre (c));
                g.setColour (juce::Colours::white.withAlpha (0.10f));
                g.fillEllipse (juce::Rectangle<float> (s, s).withCentre (c.translated (s * 0.5f, s * 0.5f)));
            }
            // dust
            for (int i = 0; i < 300; ++i)
            {
                g.setColour ((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.03f + rng.nextFloat() * 0.04f));
                const float s = 0.6f + rng.nextFloat() * 0.8f;
                g.fillEllipse (rng.nextFloat() * S, rng.nextFloat() * S, s, s);
            }
            return t;
        }();
        return im;
    }

    /** Brushed metal's grain: fine horizontal lines (a tile, repeating). */
    inline const juce::Image& grain()
    {
        static const juce::Image im = []
        {
            juce::Image t (juce::Image::ARGB, tileSize, 128, true);
            juce::Graphics g (t);
            juce::Random rng (1234);
            for (int y = 0; y < 128; ++y)
            {
                g.setColour ((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.018f + 0.035f * rng.nextFloat()));
                g.drawHorizontalLine (y, 0.0f, (float) tileSize);
                // (a few streaks along a line: never quite even)
                for (int k = 0; k < 3; ++k)
                {
                    const float x = rng.nextFloat() * (float) tileSize, w = 30.0f + rng.nextFloat() * 120.0f;
                    g.setColour (juce::Colours::white.withAlpha (0.02f * rng.nextFloat()));
                    g.drawHorizontalLine (y, x, juce::jmin ((float) tileSize, x + w));
                }
            }
            return t;
        }();
        return im;
    }

    inline void fillTiled (juce::Graphics& g, const juce::Image& img, juce::Rectangle<float> r, float seed, float opacity)
    {
        if (r.isEmpty() || opacity <= 0.0f) return;
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.getSmallestIntegerContainer());
        const auto ox = (float) (((int) (seed * 7919.0f)) % img.getWidth()), oy = (float) (((int) (seed * 104729.0f)) % img.getHeight());
        g.setFillType (juce::FillType (img, juce::AffineTransform::translation (std::floor (r.getX()) - ox, std::floor (r.getY()) - oy)));
        g.setOpacity (opacity);
        g.fillRect (r);
    }

    /** Lightly used, over a panel. */
    inline void apply (juce::Graphics& g, juce::Rectangle<float> r, float seed = 0.0f, float amount = 1.0f)
    {
        fillTiled (g, tile(), r, seed, amount);
    }

    /** Brushed metal's grain, over a panel. */
    inline void brushed (juce::Graphics& g, juce::Rectangle<float> r, float seed = 0.0f, float amount = 1.0f)
    {
        fillTiled (g, grain(), r, seed, amount);
    }

    /** A soft shadow under something sitting on a panel (a knob, a fader cap, a unit in a rack). */
    inline void shadow (juce::Graphics& g, juce::Rectangle<float> r, float corner, float depth = 4.0f, float strength = 0.35f)
    {
        for (int i = 3; i >= 1; --i)
        {
            const float k = (float) i / 3.0f;
            g.setColour (juce::Colours::black.withAlpha (strength * (1.0f - k * 0.6f) / 3.0f));
            g.fillRoundedRectangle (r.translated (depth * 0.4f, depth).expanded (depth * k), corner + depth * k);
        }
    }
}
