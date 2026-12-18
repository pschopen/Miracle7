// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Theme.h"

namespace miracle::theme
{
using namespace juce;

Font sans (float size, bool semibold, float tracking)
{
#if JUCE_MAC
    auto o = FontOptions().withName ("Helvetica Neue").withStyle (semibold ? "Medium" : "Regular");
#elif JUCE_WINDOWS
    auto o = FontOptions().withName ("Segoe UI").withStyle (semibold ? "Semibold" : "Regular");
#else
    auto o = FontOptions().withStyle (semibold ? "Bold" : "Regular");
#endif
    return Font (o.withPointHeight (size).withKerningFactor (tracking));
}

Font logo (float size)
{
#if JUCE_MAC
    auto o = FontOptions().withName ("Avenir Next").withStyle ("Ultra Light");
#elif JUCE_WINDOWS
    auto o = FontOptions().withName ("Segoe UI").withStyle ("Light");
#else
    auto o = FontOptions();
#endif
    return Font (o.withPointHeight (size).withKerningFactor (0.5f));
}

float drawTracked (Graphics& g, const String& s, const Font& f, float x, float y, float h, Justification just, float w)
{
    const float width = GlyphArrangement::getStringWidth (f, s);
    g.setFont (f);
    if (w <= 0.0f)
        w = width + 4.0f;
    g.drawText (s, Rectangle<float> (x, y, w, h), just, false);
    return width;
}

void drawScreen (Graphics& g, Rectangle<float> r, float radius)
{
    g.setColour (Colours::white.withAlpha (0.06f));
    g.fillRoundedRectangle (r.translated (0, 1), radius);
    g.setColour (screen);
    g.fillRoundedRectangle (r, radius);
    // inner shadow at the top edge
    ColourGradient shade (Colours::black.withAlpha (0.85f), r.getX(), r.getY(), Colours::transparentBlack, r.getX(),
                          r.getY() + 10.0f, false);
    g.saveState();
    Path clip;
    clip.addRoundedRectangle (r, radius);
    g.reduceClipRegion (clip);
    g.setGradientFill (shade);
    g.fillRect (r.withHeight (10.0f));
    g.restoreState();
    g.setColour (Colours::black);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void drawLed (Graphics& g, Point<float> c, float d, Colour colour, bool on)
{
    const auto r = Rectangle<float> (d, d).withCentre (c);
    if (on)
    {
        g.setColour (colour.withAlpha (0.25f));
        g.fillEllipse (r.expanded (d * 0.6f));
        g.setColour (colour);
        g.fillEllipse (r);
    }
    else
    {
        g.setColour (ledOff);
        g.fillEllipse (r);
    }
}

void drawPill (Graphics& g, Rectangle<float> r, bool active, Colour activeColour, bool hover)
{
    const float rad = r.getHeight() * 0.5f;
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r.translated (0, 1), rad);
    g.setColour (pill);
    g.fillRoundedRectangle (r, rad);
    g.setColour (Colours::white.withAlpha (0.05f));
    g.drawLine (r.getX() + rad, r.getY() + 1.5f, r.getRight() - rad, r.getY() + 1.5f, 1.0f);
    g.setColour (active ? activeColour.withAlpha (0.5f) : (hover ? Colour (0xff3a3f47) : pillBorder));
    g.drawRoundedRectangle (r.reduced (0.5f), rad - 0.5f, 1.0f);
}

namespace
{
    Point<float> polar (Point<float> c, float radius, float deg)
    {
        const float a = degreesToRadians (deg);
        return { c.x + radius * std::sin (a), c.y - radius * std::cos (a) };
    }
} // namespace

void drawKnobRing (Graphics& g, Rectangle<float> area, float kd, float value, bool big, Colour ringColour, bool glow)
{
    const auto c = area.getCentre();
    const int N = big ? 31 : (kd > 70 ? 25 : 21);
    const float r1 = kd * 0.5f + (big ? 9.0f : 6.0f), r2 = r1 + (big ? 11.0f : (kd > 70 ? 7.0f : 5.0f));
    const float sw = big ? 3.2f : 2.6f;
    const int on = roundToInt (jlimit (0.0f, 1.0f, value) * (N - 1));

    Path lit, dim;
    for (int i = 0; i < N; ++i)
    {
        const float a = -135.0f + 270.0f * (float) i / (float) (N - 1);
        auto& p = i <= on ? lit : dim;
        p.startNewSubPath (polar (c, r1, a));
        p.lineTo (polar (c, r2, a));
    }
    const PathStrokeType stroke (sw, PathStrokeType::curved, PathStrokeType::rounded);
    g.setColour (ringOff);
    g.strokePath (dim, stroke);
    if (glow)
    {
        g.setColour (ringColour.withAlpha (0.22f));
        g.strokePath (lit, PathStrokeType (sw + 4.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    g.setColour (ringColour);
    g.strokePath (lit, stroke);
}

void drawKnobBody (Graphics& g, Rectangle<float> area, float kd, bool big)
{
    // drop shadow, collar, matte cap
    const auto c = area.getCentre();
    const auto body = Rectangle<float> (kd, kd).withCentre (c);
    Path circle;
    circle.addEllipse (body);
    DropShadow (Colours::black.withAlpha (0.6f), big ? 30 : 14, { 0, big ? 16 : 8 }).drawForPath (g, circle);
    const float c1 = big ? 4.0f : 3.0f;
    g.setColour (Colour (0xff0c0d0f));
    g.fillEllipse (body.expanded (c1 + 1.0f));
    g.setColour (Colour (0xff2a2d33));
    g.fillEllipse (body.expanded (c1));
    g.setColour (Colour (0xff0b0c0e));
    g.fillEllipse (body.expanded (1.0f));

    ColourGradient bg (Colour (0xff3b3f46), c.x, body.getY() + kd * 0.3f, Colour (0xff1a1c20), c.x, body.getBottom() + kd * 0.1f, true);
    bg.addColour (0.55, Colour (0xff25282d));
    g.setGradientFill (bg);
    g.fillEllipse (body);
    const auto face = body.reduced (kd * 0.07f);
    ColourGradient fg (Colour (0xff363a40), face.getX() + face.getWidth() * 0.42f, face.getY() + face.getHeight() * 0.28f,
                       Colour (0xff212328), face.getRight(), face.getBottom(), true);
    g.setGradientFill (fg);
    g.fillEllipse (face);
    g.setColour (Colours::black.withAlpha (0.35f));
    g.drawEllipse (face, 1.0f);
    Path rim;
    rim.addCentredArc (c.x, c.y, kd * 0.5f - 1.0f, kd * 0.5f - 1.0f, 0.0f, -1.1f, 1.1f, true);
    g.setColour (Colours::white.withAlpha (0.12f));
    g.strokePath (rim, PathStrokeType (1.0f));
}

void drawKnobIndicator (Graphics& g, Rectangle<float> area, float kd, float value, bool big)
{
    const auto c = area.getCentre();
    const float dot = big ? 8.0f : (kd > 70 ? 6.0f : 5.0f);
    const auto pos = polar (c, kd * 0.5f - kd * 0.11f - dot * 0.5f, -135.0f + 270.0f * value);
    g.setColour (Colours::white.withAlpha (0.25f));
    g.fillEllipse (Rectangle<float> (dot + 3, dot + 3).withCentre (pos));
    g.setColour (Colour (0xfff2f5f8));
    g.fillEllipse (Rectangle<float> (dot, dot).withCentre (pos));
}

void drawKnob (Graphics& g, Rectangle<float> area, float kd, float value, bool big, Colour ringColour, bool glow)
{
    drawKnobRing (g, area, kd, value, big, ringColour, glow);
    drawKnobBody (g, area, kd, big);
    drawKnobIndicator (g, area, kd, value, big);
}

void drawAlgorithmIcon (Graphics& g, int algorithm, Rectangle<float> r, Colour c, bool glow)
{
    static const char* const paths[3][2] = {
        { "M3 15V2M7 15V5M11 15V8M15 15V10M19 15V12M23 15V13.5M27 15V14.5", "" },
        { "M1 4C5 1 8 9 12 7S18 12 27 13", "M1 8C4 5 8 12 13 10S20 14 27 15" },
        { "M2 15V3H19L21 15", "M5 15V5M9 15V4M13 15V5M17 15V4" },
    };
    algorithm = jlimit (0, 2, algorithm);
    const auto t = AffineTransform::scale (r.getWidth() / 28.0f, r.getHeight() / 16.0f).translated (r.getX(), r.getY());
    for (int k = 0; k < 2; ++k)
    {
        if (*paths[algorithm][k] == 0)
            continue;
        auto p = Drawable::parseSVGPath (paths[algorithm][k]);
        p.applyTransform (t);
        const float w = k == 0 ? 1.5f : 1.2f;
        if (glow && k == 0)
        {
            g.setColour (c.withAlpha (0.25f));
            g.strokePath (p, PathStrokeType (w + 3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (k == 0 ? c : c.withAlpha (0.5f));
        g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
    }
}
} // namespace miracle::theme
