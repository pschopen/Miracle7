// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Look of the "graphite" panel: colours, fonts and shared drawing.
#pragma once

#include <JuceHeader.h>

namespace miracle::theme
{
inline const juce::Colour blue { 0xff4fb0ff }, blueDim { 0xff2e4a66 }, blueText { 0xff6fb4f5 }, blueBright { 0xffa6d8ff },
    red { 0xffff5b4a }, text { 0xffd3d7dd }, textMid { 0xff9aa1ab }, textDim { 0xff8a919b }, textOff { 0xff4a5059 },
    pill { 0xff1d2025 }, pillBorder { 0xff2b2f36 }, screen { 0xff05080c }, ledOff { 0xff2a313b }, ringOff { 0xff202833 };

/** Sans serif UI font (tracking as a fraction of the size). */
juce::Font sans (float size, bool semibold = false, float tracking = 0.0f);
/** Light, wide font for the logo. */
juce::Font logo (float size);

/** Draws text with letter spacing, left aligned at x, vertically centred in [y, y+h]. Returns the width. */
float drawTracked (juce::Graphics& g, const juce::String& s, const juce::Font& f, float x, float y, float h,
                   juce::Justification just = juce::Justification::centredLeft, float w = 0.0f);

/** Rounded inset screen (display, curve). */
void drawScreen (juce::Graphics& g, juce::Rectangle<float> r, float radius = 6.0f);

/** Small round LED. */
void drawLed (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour colour, bool on);

/** Pill shaped button body like the top bar buttons. */
void drawPill (juce::Graphics& g, juce::Rectangle<float> r, bool active, juce::Colour activeColour, bool hover);

/** Knob with segmented LED ring. value 0..1. */
void drawKnob (juce::Graphics& g, juce::Rectangle<float> area, float knobDiameter, float value, bool big,
               juce::Colour ringColour, bool glow);
/** The three layers of drawKnob, for callers that cache the static body: ring, body (shadow, collar, cap), indicator. */
void drawKnobRing (juce::Graphics& g, juce::Rectangle<float> area, float knobDiameter, float value, bool big,
                   juce::Colour ringColour, bool glow);
void drawKnobBody (juce::Graphics& g, juce::Rectangle<float> area, float knobDiameter, bool big);
void drawKnobIndicator (juce::Graphics& g, juce::Rectangle<float> area, float knobDiameter, float value, bool big);

/** Pictograms for the algorithms (0 Classic, 1 Fluid), drawn into r. */
void drawAlgorithmIcon (juce::Graphics& g, int algorithm, juce::Rectangle<float> r, juce::Colour c, bool glow);
} // namespace miracle::theme
