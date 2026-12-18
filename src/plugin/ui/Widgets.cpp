// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Widgets.h"
#include "DotMatrix.h"
#include "Theme.h"
#include "../Parameters.h"
#include "../PluginProcessor.h"
#include "../Presets.h"

namespace miracle
{
using namespace juce;

//==============================================================================
ValueField::ValueField (Processor& p, const String& paramId) : proc (p), id (paramId)
{
    param = p.state.getParameter (id);
    setMouseCursor (MouseCursor::IBeamCursor);
    setTooltip ("Click to enter a value.");
}

ValueField::~ValueField()
{
    editing = false;
    editor.reset();
}

void ValueField::resized()
{
    if (editor != nullptr)
        editor->setBounds (getLocalBounds());
}

void ValueField::paint (Graphics& g)
{
    if (editing)
        return;
    g.setColour (colour ? colour() : theme::blueText);
    const auto value = param != nullptr ? param->getCurrentValueAsText() : String();
    theme::drawTracked (g, value, theme::sans (fontSize, false, 0.02f), 0, 0, (float) getHeight(), justification, (float) getWidth());
}

void ValueField::mouseUp (const MouseEvent& e)
{
    if (! editing && getLocalBounds().contains (e.getPosition()) && ! e.mouseWasDraggedSinceMouseDown())
        startEdit();
}

void ValueField::startEdit()
{
    if (param == nullptr)
        return;
    editing = true;
    editor = std::make_unique<TextEditor>();
    auto& ed = *editor;
    ed.setFont (theme::sans (fontSize));
    ed.setJustification (justification == Justification::centred ? Justification::centred
                         : justification.testFlags (Justification::right) ? Justification::centredRight
                                                                            : Justification::centredLeft);
    ed.setIndents (2, 0);
    ed.setBorder ({});
    ed.setColour (TextEditor::backgroundColourId, Colour (0xff0a0f15));
    ed.setColour (TextEditor::textColourId, theme::blueBright);
    ed.setColour (TextEditor::outlineColourId, theme::blue.withAlpha (0.5f));
    ed.setColour (TextEditor::focusedOutlineColourId, theme::blue);
    ed.setColour (TextEditor::highlightColourId, theme::blue.withAlpha (0.35f));
    ed.setColour (TextEditor::highlightedTextColourId, Colours::white);
    ed.setColour (CaretComponent::caretColourId, theme::blueBright);
    ed.setText (param->getCurrentValueAsText(), false);
    ed.onReturnKey = [this] { endEdit (true); };
    ed.onEscapeKey = [this] { endEdit (false); };
    ed.onFocusLost = [this] { endEdit (true); };
    addAndMakeVisible (ed);
    ed.setBounds (getLocalBounds());
    ed.selectAll();
    ed.grabKeyboardFocus();
    repaint();
}

void ValueField::endEdit (bool commit)
{
    if (! editing || editor == nullptr)
        return;
    editing = false;
    const auto text = editor->getText();
    float v = 0;
    if (commit && param != nullptr && parseTyped (id, text, v))
    {
        proc.undo.beginNewTransaction();
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (v));
        param->endChangeGesture();
        if (onTouch)
            onTouch (id);
    }
    // the editor is still inside its own callback: hide it now, delete it afterwards
    editor->setVisible (false);
    SafePointer<ValueField> safe (this);
    MessageManager::callAsync ([safe] {
        if (safe != nullptr && ! safe->editing)
            safe->editor.reset();
    });
    repaint();
}

//==============================================================================
Knob::Knob (Processor& p, const String& paramId, const String& l, Kind k, const String& mn, const String& mx)
    : id (paramId), proc (p), label (l), minText (mn), maxText (mx), kind (k), valueField (p, paramId)
{
    setInterceptsMouseClicks (false, true);
    dial.setSliderStyle (Slider::RotaryVerticalDrag);
    dial.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    dial.setMouseDragSensitivity (220);
    dial.setVelocityModeParameters (0.5, 1, 0.0, true, ModifierKeys::shiftModifier);
    dial.setWantsKeyboardFocus (false);
    addAndMakeVisible (dial);
    param = p.state.getParameter (id);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.state, id, dial);
    refreshPresetValue();
    dial.onDragStart = [this] {
        proc.undo.beginNewTransaction();
        if (onTouch)
            onTouch (id);
    };
    dial.onValueChange = [this] { repaint(); };
    dial.setTitle (label);
    dial.setTooltip (parameterTooltip (id));

    valueField.fontSize = k == Kind::big ? 16.0f : 13.0f;
    valueField.colour = [this] { return isTouched && isTouched() ? theme::blueBright : theme::blueText; };
    valueField.onTouch = [this] (const String& i) {
        if (onTouch)
            onTouch (i);
    };
    addAndMakeVisible (valueField);

    const int s = dialSize();
    setSize (jmax (s + 20, 110), labelHeight() + gap() + s + gap() + 18);
}

Knob::~Knob() { attachment.reset(); }

void Knob::placeAt (float centreX, float top)
{
    setTopLeftPosition (roundToInt (centreX - getWidth() * 0.5f), roundToInt (top));
}

void Knob::resized()
{
    const int s = dialSize();
    dial.setBounds ((getWidth() - s) / 2, labelHeight() + gap(), s, s);
    valueField.setBounds (0, labelHeight() + 2 * gap() + s, getWidth(), 18);
}

void Knob::refreshPresetValue() { dial.setDoubleClickReturnValue (true, proc.presetValue (id)); }

void Knob::refreshTouched() { valueField.repaint(); }

void Knob::paint (Graphics& g)
{
    const bool big = kind == Kind::big;
    g.setColour (theme::text);
    theme::drawTracked (g, label, theme::sans (big ? 15.0f : 12.0f, true, 0.04f), 0, 0, (float) labelHeight(),
                        Justification::centred, (float) getWidth());
}

void Knob::Dial::paint (Graphics& g)
{
    const bool big = owner.kind == Kind::big;
    const bool bypassed = owner.isBypassed && owner.isBypassed();
    const float prop = (float) valueToProportionOfLength (getValue());
    const auto area = getLocalBounds().toFloat();
    const float kd = (float) (big ? bigKnob : smallKnob);
    theme::drawKnobRing (g, area, kd, prop, big, bypassed ? theme::blueDim : theme::blue, ! bypassed);

    // the body never changes: render it (with its blurred drop shadow) once per size and pixel scale
    const float sf = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (body.isNull() || std::abs (sf - bodyScale) > 0.01f)
    {
        bodyScale = sf;
        body = Image (Image::ARGB, jmax (1, roundToInt (area.getWidth() * sf)), jmax (1, roundToInt (area.getHeight() * sf)), true);
        Graphics bg (body);
        bg.addTransform (AffineTransform::scale (sf));
        theme::drawKnobBody (bg, area, kd, big);
    }
    g.drawImageTransformed (body, AffineTransform::scale (area.getWidth() / (float) body.getWidth(),
                                                          area.getHeight() / (float) body.getHeight()));
    theme::drawKnobIndicator (g, area, kd, prop, big);
    if (owner.minText.isNotEmpty())
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float r = bigKnob * 0.5f + 9.0f + 11.0f + 13.0f;
        const float a = degreesToRadians (135.0f);
        g.setColour (Colour (0xff7d848e));
        const auto f = theme::sans (10.0f, false, 0.08f);
        theme::drawTracked (g, owner.minText, f, c.x - r * std::sin (a) - 20.0f, c.y + r * std::cos (a) * -1.0f - 2.0f, 12.0f,
                            Justification::centred, 40.0f);
        theme::drawTracked (g, owner.maxText, f, c.x + r * std::sin (a) - 20.0f, c.y + r * std::cos (a) * -1.0f - 2.0f, 12.0f,
                            Justification::centred, 40.0f);
    }
}

//==============================================================================
void PillButton::paintButton (Graphics& g, bool highlighted, bool)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    theme::drawPill (g, r, on, ledRed ? theme::red : theme::blue, highlighted && isEnabled());
    if (! icon.isEmpty())
    {
        auto p = icon;
        p.applyTransform (p.getTransformToScaleToFit (Rectangle<float> (14, 14).withCentre (r.getCentre()), true));
        g.setColour (dimmed ? theme::textOff : Colour (0xffc7ccd3));
        g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        return;
    }
    const auto font = theme::sans (11.0f, true, 0.12f);
    const auto text = getButtonText();
    const float tw = GlyphArrangement::getStringWidth (font, text);
    const float lead = showLed ? 14.0f : (algorithm >= 0 ? 36.0f : 0.0f);
    const float x0 = (r.getWidth() - (lead + tw)) * 0.5f + r.getX();
    const float cy = r.getCentreY();
    if (showLed)
        theme::drawLed (g, { x0 + 3.0f, cy }, 6.0f, ledRed ? theme::red : theme::blue, on);
    if (algorithm >= 0)
        theme::drawAlgorithmIcon (g, algorithm, { x0, cy - 7.5f, 26.0f, 15.0f }, on ? theme::blue : Colour (0xff6b727c), on);
    g.setColour (on ? Colour (0xffe8f2ff) : theme::textMid);
    theme::drawTracked (g, text, font, x0 + lead, r.getY(), r.getHeight(), Justification::centredLeft, tw + 10.0f);
}

//==============================================================================
AlgorithmSwitch::AlgorithmSwitch() { setMouseCursor (MouseCursor::PointingHandCursor); }

Rectangle<float> AlgorithmSwitch::screen() const
{
    return Rectangle<float> (356.0f, 34.0f).withCentre (getLocalBounds().toFloat().getCentre());
}

int AlgorithmSwitch::zoneAt (Point<float> p) const
{
    const auto r = screen();
    if (! r.expanded (2.0f).contains (p))
        return -1;
    if (p.x < r.getX() + 30.0f) return 0;
    if (p.x > r.getRight() - 30.0f) return 1;
    return 2;
}

void AlgorithmSwitch::setValue (int v, bool animate)
{
    v = jlimit (0, 1, v);
    if (v == value && ! isTimerRunning() && std::abs (pos - (float) v) < 0.001f)
        return;
    value = v;
    if (animate)
        startTimerHz (60);
    else
    {
        pos = (float) v;
        repaint();
    }
}

void AlgorithmSwitch::timerCallback()
{
    const float target = (float) value;
    pos += (target - pos) * 0.35f;
    if (std::abs (target - pos) < 0.02f)
    {
        pos = target;
        stopTimer();
    }
    repaint();
}

void AlgorithmSwitch::mouseDown (const MouseEvent& e)
{
    if (zoneAt (e.position) < 0)
        return;
    // two algorithms: either arrow and the name all step to the other one (wrapping, like the preset arrows)
    setValue (1 - value, true);
    if (onChange)
        onChange (value);
}

void AlgorithmSwitch::mouseMove (const MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z != hover)
    {
        hover = z;
        repaint();
    }
}

void AlgorithmSwitch::mouseExit (const MouseEvent&)
{
    hover = -1;
    repaint();
}

void AlgorithmSwitch::resized()
{
    for (auto& im : glow)
        im = {};
}

void AlgorithmSwitch::drawLayer (Graphics& g, int layer, Colour colour, int hot) const
{
    // arrows and the name in the display's dot matrix font, standing on the panel
    const auto r = screen();
    const float pitch = 2.3f;
    const float y = r.getCentreY() - 4.0f * pitch;
    if (layer == 0)
    {
        // the font's own < and >, so they share the dots, colour and glow of the name
        for (int side = 0; side < 2; ++side)
        {
            const float gx = (side == 1 ? r.getRight() - 15.0f : r.getX() + 15.0f) - 2.5f * pitch;
            DotMatrix::drawText (g, side == 1 ? ">" : "<", gx, y, pitch, side == hot ? Colour (0xffd2ebff) : colour,
                                 Colours::transparentBlack, false);
        }
        return;
    }
    const char* names[2] = { "CLASSIC ALGORITHM", "FLUID ALGORITHM" };
    const float cx = r.getCentreX() - (DotMatrix::textWidth (names[0], pitch) - pitch) * 0.5f;
    const int side = layer - 1;
    const float x = cx + (side == 0 ? 0.0f : 6.0f * pitch); // two characters shorter: one cell in, same grid
    DotMatrix::drawText (g, names[side], x, y, pitch, colour, Colours::transparentBlack, false);
}

void AlgorithmSwitch::paint (Graphics& g)
{
    const Colour on (0xffa6d5ff);
    const float alpha[3] = { 1.0f, jlimit (0.0f, 1.0f, 1.0f - pos), jlimit (0.0f, 1.0f, pos) };

    // glow: each layer rendered once into a small image and blurred; a blurred halo needs no full resolution,
    // and the cached layers are only cross faded when the algorithm changes
    constexpr float gs = 0.5f;
    const auto area = getLocalBounds();
    const auto toLogical = AffineTransform::scale (1.0f / gs);
    for (int layer = 0; layer < 3; ++layer)
    {
        if (alpha[layer] < 0.01f)
            continue;
        if (glow[layer].isNull())
        {
            const int w = jmax (1, roundToInt ((float) area.getWidth() * gs)), h = jmax (1, roundToInt ((float) area.getHeight() * gs));
            Image src (Image::ARGB, w, h, true);
            {
                Graphics lg (src);
                lg.addTransform (AffineTransform::scale (gs));
                drawLayer (lg, layer, on, -1); // the glow ignores hover
            }
            glow[layer] = Image (Image::ARGB, w, h, true);
            ImageConvolutionKernel kernel (roundToInt (15.0f * gs) | 1);
            kernel.createGaussianBlur (4.2f * gs);
            kernel.applyToImage (glow[layer], src, src.getBounds());
        }
        g.setOpacity (alpha[layer]);
        g.drawImageTransformed (glow[layer], toLogical);
        g.setOpacity (0.9f * alpha[layer]);
        g.drawImageTransformed (glow[layer], toLogical); // a second pass makes the halo fuller near the dots
    }
    g.setOpacity (1.0f);

    drawLayer (g, 0, on, hover);
    for (int layer = 1; layer < 3; ++layer)
        if (alpha[layer] >= 0.01f)
            drawLayer (g, layer, (hover == 2 ? Colour (0xffd2ebff) : on).withAlpha (alpha[layer]), hover);
}

void TabButton::paintButton (Graphics& g, bool highlighted, bool)
{
    const bool on = getToggleState();
    const auto r = getLocalBounds().toFloat();
    g.setColour (on ? Colour (0xffe8f2ff) : (highlighted ? Colour (0xffb5bcc6) : theme::textDim));
    theme::drawTracked (g, getButtonText(), theme::sans (11.0f, true, 0.16f), 0, 0, r.getHeight() - 2.0f,
                        Justification::centred, r.getWidth());
    if (on)
    {
        g.setColour (theme::blue.withAlpha (0.25f));
        g.fillRect (r.withTop (r.getBottom() - 5.0f).reduced (0, 0).withTrimmedBottom (2.0f));
        g.setColour (theme::blue);
        g.fillRect (r.withTop (r.getBottom() - 2.0f));
    }
}

void ArrowButton::paintButton (Graphics& g, bool highlighted, bool)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    Path p;
    const float s = pointsRight ? 1.0f : -1.0f;
    p.startNewSubPath (c.x - 3.0f * s, c.y - 6.0f);
    p.lineTo (c.x + 3.0f * s, c.y);
    p.lineTo (c.x - 3.0f * s, c.y + 6.0f);
    g.setColour (highlighted ? theme::blueBright : theme::blue);
    g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
}

//==============================================================================
namespace
{
    constexpr float kPx = 10.0f, kPy = 8.0f, X0 = 34.0f, X1 = 512.0f, Y0 = 6.0f, Y1 = 110.0f;
    const float kLogR = std::log10 (400.0f);
    float xF (float f) { return kPx + X0 + std::log10 (f / 20.0f) / 3.0f * (X1 - X0); }
    float fX (float x) { return 20.0f * std::pow (10.0f, 3.0f * (x - kPx - X0) / (X1 - X0)); }
    float yT (float t) { return kPy + jlimit (Y0, Y1, Y1 - (std::log10 (t) + 1.0f) / kLogR * (Y1 - Y0)); }
    float tY (float y) { return std::pow (10.0f, (Y1 - (y - kPy)) / (Y1 - Y0) * kLogR - 1.0f); }
    const StringArray curveIds { pid::decay, pid::lowMult, pid::lowFreq, pid::highMult, pid::highFreq, pid::size,
                                 pid::character, pid::bypass };
} // namespace

CurveView::CurveView (Processor& p) : proc (p)
{
    for (const auto& i : curveIds)
        proc.state.addParameterListener (i, this);
    setTooltip ("Reverb time over frequency. Drag L or H: crossover frequency and multiplier of the low or high band. "
                "Double-click a point: preset value.");
}

CurveView::~CurveView()
{
    for (const auto& i : curveIds)
        proc.state.removeParameterListener (i, this);
    cancelPendingUpdate();
}

Point<float> CurveView::handlePos (bool high) const
{
    const float d = getPlain (proc.state, pid::decay);
    const float m = getPlain (proc.state, high ? pid::highMult : pid::lowMult);
    const float f = getPlain (proc.state, high ? pid::highFreq : pid::lowFreq);
    return { xF (f), yT (d * m) };
}

int CurveView::hitHandle (Point<float> p) const
{
    for (int h = 1; h >= 0; --h)
        if (p.getDistanceFrom (handlePos (h == 1)) < 16.0f)
            return h;
    return -1;
}

void CurveView::paint (Graphics& g)
{
    const bool bypassed = isBypassed && isBypassed();
    const auto colour = bypassed ? theme::blueDim : theme::blue;
    const auto screen = Rectangle<float> (0, 0, (float) getWidth(), 144.0f);
    theme::drawScreen (g, screen);

    Path grid, major;
    for (float f : { 50.0f, 200.0f, 500.0f, 2000.0f, 5000.0f })
        grid.addLineSegment ({ xF (f), kPy + Y0, xF (f), kPy + Y1 }, 1.0f);
    for (float t : { 0.2f, 0.5f, 2.0f, 5.0f, 20.0f })
        grid.addLineSegment ({ kPx + X0, yT (t), kPx + X1, yT (t) }, 1.0f);
    for (float f : { 100.0f, 1000.0f, 10000.0f })
        major.addLineSegment ({ xF (f), kPy + Y0, xF (f), kPy + Y1 }, 1.0f);
    for (float t : { 1.0f, 10.0f })
        major.addLineSegment ({ kPx + X0, yT (t), kPx + X1, yT (t) }, 1.0f);
    g.setColour (Colour (0xff121a24));
    g.fillPath (grid);
    g.setColour (Colour (0xff1d2a3a));
    g.fillPath (major);

    const auto params = engineParams (proc.state);
    Path line;
    for (int i = 0; i <= 160; ++i)
    {
        const float f = 20.0f * std::pow (1000.0f, (float) i / 160.0f);
        const Point<float> pt (xF (f), yT ((float) miracle::Engine::decayAt (params, f)));
        if (i == 0)
            line.startNewSubPath (pt);
        else
            line.lineTo (pt);
    }
    Path fill (line);
    fill.lineTo (kPx + X1, kPy + Y1);
    fill.lineTo (kPx + X0, kPy + Y1);
    fill.closeSubPath();
    g.setGradientFill (ColourGradient (colour.withAlpha (bypassed ? 0.06f : 0.22f), 0, kPy + Y0, colour.withAlpha (0.0f), 0,
                                       kPy + Y1, false));
    g.fillPath (fill);

    const float decay = getPlain (proc.state, pid::decay);
    Path mid;
    mid.startNewSubPath (kPx + X0, yT (decay));
    mid.lineTo (kPx + X1, yT (decay));
    Path dashed;
    const float dashes[] = { 2.0f, 4.0f };
    PathStrokeType (1.0f).createDashedStroke (dashed, mid, dashes, 2);
    g.setColour (Colour (0xff2f5578));
    g.fillPath (dashed);

    if (! bypassed)
    {
        g.setColour (colour.withAlpha (0.25f));
        g.strokePath (line, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    g.setColour (colour);
    g.strokePath (line, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));

    for (int h = 0; h < 2; ++h)
    {
        const auto c = handlePos (h == 1);
        g.setColour (theme::screen);
        g.fillEllipse (Rectangle<float> (14, 14).withCentre (c));
        g.setColour (dragging == h ? theme::blueBright : colour);
        g.drawEllipse (Rectangle<float> (14, 14).withCentre (c), 1.6f);
        g.fillEllipse (Rectangle<float> (4, 4).withCentre (c));
    }

    const Colour labelColour (0xff6f8fb3);
    const auto small = theme::sans (10.0f);
    g.setColour (labelColour);
    for (auto [f, t] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        theme::drawTracked (g, t, small, xF (f) - 20.0f, kPy + 114.0f, 12.0f, Justification::centred, 40.0f);
    for (auto [t, s] : { std::pair<float, const char*> { 0.2f, "0.2s" }, { 1.0f, "1s" }, { 10.0f, "10s" } })
        theme::drawTracked (g, s, small, kPx + 4.0f, yT (t) - 14.0f, 12.0f, Justification::centredLeft, 30.0f);

    // legend below the screen
    auto txt = [&] (const String& head, const String& value, float x, Justification j) {
        const auto f = theme::sans (11.0f, false, 0.04f);
        const float hw = GlyphArrangement::getStringWidth (f, head + " "), vw = GlyphArrangement::getStringWidth (f, value);
        float x0 = x;
        if (j == Justification::centred) x0 = x - (hw + vw) * 0.5f;
        if (j == Justification::right) x0 = x - (hw + vw);
        g.setColour (theme::textDim);
        theme::drawTracked (g, head, f, x0, 150.0f, 16.0f);
        g.setColour (Colour (0xff8cc8ff));
        theme::drawTracked (g, value, f, x0 + hw, 150.0f, 16.0f);
    };
    auto text = [&] (const String& id) {
        auto* p = proc.state.getParameter (id);
        return p != nullptr ? p->getCurrentValueAsText() : String();
    };
    const auto dot = String::fromUTF8 (" \xc2\xb7 ");
    txt ("Low", text (pid::lowMult) + dot + text (pid::lowFreq), 0.0f, Justification::left);
    txt ("Mid", text (pid::decay), getWidth() * 0.5f, Justification::centred);
    txt ("High", text (pid::highMult) + dot + text (pid::highFreq), (float) getWidth(), Justification::right);
}

void CurveView::mouseMove (const MouseEvent& e)
{
    setMouseCursor (hitHandle (e.position) >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
}

void CurveView::mouseDown (const MouseEvent& e)
{
    dragging = hitHandle (e.position);
    if (dragging < 0)
        return;
    proc.undo.beginNewTransaction();
    for (const auto& i : dragging == 1 ? StringArray { pid::highMult, pid::highFreq } : StringArray { pid::lowMult, pid::lowFreq })
        if (auto* p = proc.state.getParameter (i))
            p->beginChangeGesture();
    if (onTouch)
        onTouch (dragging == 1 ? pid::highMult : pid::lowMult);
    repaint();
}

void CurveView::mouseDrag (const MouseEvent& e)
{
    if (dragging < 0)
        return;
    const float decay = getPlain (proc.state, pid::decay);
    const float f = fX (e.position.x), mult = tY (e.position.y) / jmax (0.01f, decay);
    auto set = [this] (const String& i, float v) {
        if (auto* p = proc.state.getParameter (i))
            p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().getRange().clipValue (v)));
    };
    set (dragging == 1 ? pid::highFreq : pid::lowFreq, f);
    set (dragging == 1 ? pid::highMult : pid::lowMult, mult);
}

void CurveView::mouseUp (const MouseEvent&)
{
    if (dragging < 0)
        return;
    for (const auto& i : dragging == 1 ? StringArray { pid::highMult, pid::highFreq } : StringArray { pid::lowMult, pid::lowFreq })
        if (auto* p = proc.state.getParameter (i))
            p->endChangeGesture();
    dragging = -1;
    repaint();
}

void CurveView::mouseDoubleClick (const MouseEvent& e)
{
    const int h = hitHandle (e.position);
    if (h < 0)
        return;
    proc.undo.beginNewTransaction();
    for (const auto& i : h == 1 ? StringArray { pid::highMult, pid::highFreq } : StringArray { pid::lowMult, pid::lowFreq })
        setPlain (proc.state, i, proc.presetValue (i));
    if (onTouch)
        onTouch (h == 1 ? pid::highMult : pid::lowMult);
}

//==============================================================================
namespace
{
    // equaliser plot: 20 Hz .. 20 kHz, -18 .. +18 dB inside the screen; band values below it
    constexpr float eX0 = 44.0f, eX1 = 524.0f, eY0 = 12.0f, eY1 = 104.0f, eScreenH = 124.0f, eDb = 18.0f;
    float exF (float f) { return eX0 + std::log10 (f / 20.0f) / 3.0f * (eX1 - eX0); }
    float efX (float x) { return 20.0f * std::pow (10.0f, 3.0f * (x - eX0) / (eX1 - eX0)); }
    float eyG (float db) { return jlimit (eY0 - 4.0f, eY1 + 4.0f, (eY0 + eY1) * 0.5f - db / eDb * (eY1 - eY0) * 0.5f); }
    float egY (float y) { return ((eY0 + eY1) * 0.5f - y) / ((eY1 - eY0) * 0.5f) * eDb; }
    const char* const eqNames[5] = { "LOW", "LO-MID", "MID", "HI-MID", "HIGH" };
    bool eqShelf (int b) { return b == 0 || b == 4; }
} // namespace

EqView::EqView (Processor& p) : proc (p)
{
    for (int b = 0; b < 5; ++b)
    {
        for (const auto& id : { pid::eqFreq[b], pid::eqGain[b], pid::eqQ[b] })
        {
            if (id.isEmpty())
                continue;
            proc.state.addParameterListener (id, this);
            auto f = std::make_unique<ValueField> (p, id);
            f->fontSize = 11.0f;
            f->justification = id == pid::eqFreq[b] ? Justification::centredLeft : Justification::centredRight;
            f->colour = [this, b] { return b == hover || b == dragging ? theme::blueBright : Colour (0xff8cc8ff); };
            f->setTooltip (parameterTooltip (id) + " Click to enter a value.");
            f->onTouch = [this] (const String& i) {
                if (onTouch)
                    onTouch (i);
            };
            addAndMakeVisible (*f);
            fields.push_back (std::move (f));
        }
    }
    proc.state.addParameterListener (pid::bypass, this);
    setTooltip ("Equaliser on the reverb signal. Drag a point: frequency and gain. Mouse wheel on a point: bandwidth "
                "(bands 2-4). Double-click a point: preset value.");
}

EqView::~EqView()
{
    for (int b = 0; b < 5; ++b)
        for (const auto& id : { pid::eqFreq[b], pid::eqGain[b], pid::eqQ[b] })
            if (id.isNotEmpty())
                proc.state.removeParameterListener (id, this);
    proc.state.removeParameterListener (pid::bypass, this);
    cancelPendingUpdate();
}

void EqView::resized()
{
    const float colW = (float) getWidth() / 5.0f;
    size_t i = 0;
    for (int b = 0; b < 5; ++b)
    {
        const int x = roundToInt (b * colW) + 7, w = roundToInt (colW) - 14, half = w / 2;
        fields[i++]->setBounds (x, (int) eScreenH + 22, half, 16);              // frequency
        fields[i++]->setBounds (x + half, (int) eScreenH + 22, w - half, 16);   // gain
        if (! eqShelf (b))
            fields[i++]->setBounds (x + half, (int) eScreenH + 4, w - half, 16); // q
    }
}

Point<float> EqView::handlePos (int b) const
{
    return { exF (getPlain (proc.state, pid::eqFreq[b])), eyG (getPlain (proc.state, pid::eqGain[b])) };
}

int EqView::hitHandle (Point<float> p) const
{
    int best = -1;
    float bestD = 14.0f;
    for (int b = 0; b < 5; ++b)
    {
        const float d = p.getDistanceFrom (handlePos (b));
        if (d < bestD)
        {
            bestD = d;
            best = b;
        }
    }
    return best;
}

void EqView::paint (Graphics& g)
{
    const bool bypassed = isBypassed && isBypassed();
    const auto colour = bypassed ? theme::blueDim : theme::blue;
    theme::drawScreen (g, { 0, 0, (float) getWidth(), eScreenH });

    Path grid, major;
    for (float f : { 50.0f, 200.0f, 500.0f, 2000.0f, 5000.0f })
        grid.addLineSegment ({ exF (f), eY0, exF (f), eY1 }, 1.0f);
    for (float db : { -12.0f, -6.0f, 6.0f, 12.0f })
        grid.addLineSegment ({ eX0, eyG (db), eX1, eyG (db) }, 1.0f);
    for (float f : { 100.0f, 1000.0f, 10000.0f })
        major.addLineSegment ({ exF (f), eY0, exF (f), eY1 }, 1.0f);
    major.addLineSegment ({ eX0, eyG (0), eX1, eyG (0) }, 1.0f);
    g.setColour (Colour (0xff121a24));
    g.fillPath (grid);
    g.setColour (Colour (0xff1d2a3a));
    g.fillPath (major);

    float freq[5], gain[5], q[5];
    for (int b = 0; b < 5; ++b)
    {
        freq[b] = getPlain (proc.state, pid::eqFreq[b]);
        gain[b] = getPlain (proc.state, pid::eqGain[b]);
        q[b] = eqShelf (b) ? 0.7f : getPlain (proc.state, pid::eqQ[b]);
    }
    auto curve = [&] (int only) {
        Path line;
        for (int i = 0; i <= 200; ++i)
        {
            const float f = 20.0f * std::pow (1000.0f, (float) i / 200.0f);
            double db = 0;
            for (int b = 0; b < 5; ++b)
                if (only < 0 || b == only)
                    db += WetEq::bandDb (b, freq[b], gain[b], q[b], f);
            const Point<float> pt (exF (f), eyG ((float) db));
            if (i == 0)
                line.startNewSubPath (pt);
            else
                line.lineTo (pt);
        }
        return line;
    };

    const int focus = dragging >= 0 ? dragging : hover;
    if (focus >= 0)
    {
        g.setColour (colour.withAlpha (0.45f));
        g.strokePath (curve (focus), PathStrokeType (1.0f));
    }
    const auto line = curve (-1);
    Path fill (line);
    fill.lineTo (eX1, eyG (0));
    fill.lineTo (eX0, eyG (0));
    fill.closeSubPath();
    g.setColour (colour.withAlpha (bypassed ? 0.05f : 0.14f));
    g.fillPath (fill);
    if (! bypassed)
    {
        g.setColour (colour.withAlpha (0.25f));
        g.strokePath (line, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    g.setColour (colour);
    g.strokePath (line, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));

    const auto digits = theme::sans (9.0f, true);
    for (int b = 0; b < 5; ++b)
    {
        const auto c = handlePos (b);
        const auto r = Rectangle<float> (16, 16).withCentre (c);
        const bool hot = b == focus;
        g.setColour (theme::screen);
        g.fillEllipse (r);
        g.setColour (hot ? theme::blueBright : colour);
        g.drawEllipse (r, 1.5f);
        theme::drawTracked (g, String (b + 1), digits, r.getX(), r.getY(), r.getHeight(), Justification::centred, r.getWidth());
    }

    const Colour labelColour (0xff6f8fb3);
    const auto small = theme::sans (10.0f);
    g.setColour (labelColour);
    for (auto [f, t] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        theme::drawTracked (g, t, small, exF (f) - 20.0f, eY1 + 6.0f, 12.0f, Justification::centred, 40.0f);
    for (auto [db, t] : { std::pair<float, const char*> { 12.0f, "+12" }, { 0.0f, "0" }, { -12.0f, "-12" } })
        theme::drawTracked (g, t, small, 8.0f, eyG (db) - 6.0f, 12.0f, Justification::centredLeft, 30.0f);

    // band names above the values (the peaking bands show their Q on the right of that line)
    const float colW = (float) getWidth() / 5.0f;
    const auto nameFont = theme::sans (10.0f, true, 0.12f);
    for (int b = 0; b < 5; ++b)
    {
        g.setColour (b == focus ? theme::text : theme::textDim);
        theme::drawTracked (g, String (b + 1) + " " + eqNames[b], nameFont, b * colW + 7.0f, eScreenH + 4.0f, 16.0f);
        if (b > 0)
        {
            g.setColour (Colours::white.withAlpha (0.07f));
            g.fillRect (b * colW, eScreenH + 6.0f, 1.0f, (float) getHeight() - eScreenH - 8.0f);
        }
    }
}

void EqView::mouseMove (const MouseEvent& e)
{
    const int h = hitHandle (e.position);
    setMouseCursor (h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    if (h != hover)
    {
        hover = h;
        repaint();
    }
}

void EqView::mouseExit (const MouseEvent&)
{
    if (hover >= 0 && dragging < 0)
    {
        hover = -1;
        repaint();
    }
}

void EqView::mouseDown (const MouseEvent& e)
{
    dragging = hitHandle (e.position);
    if (dragging < 0)
        return;
    dragOffset = handlePos (dragging) - e.position;
    proc.undo.beginNewTransaction();
    for (const auto& i : { pid::eqFreq[dragging], pid::eqGain[dragging] })
        if (auto* p = proc.state.getParameter (i))
            p->beginChangeGesture();
    if (onTouch)
        onTouch (pid::eqGain[dragging]);
    repaint();
}

void EqView::mouseDrag (const MouseEvent& e)
{
    if (dragging < 0)
        return;
    const auto pos = e.position + dragOffset;
    auto set = [this] (const String& i, float v) {
        if (auto* p = proc.state.getParameter (i))
            p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().getRange().clipValue (v)));
    };
    set (pid::eqFreq[dragging], efX (pos.x));
    float db = egY (pos.y);
    if (std::abs (db) < 0.25f)
        db = 0.0f; // snaps to flat
    set (pid::eqGain[dragging], db);
}

void EqView::mouseUp (const MouseEvent&)
{
    if (dragging < 0)
        return;
    for (const auto& i : { pid::eqFreq[dragging], pid::eqGain[dragging] })
        if (auto* p = proc.state.getParameter (i))
            p->endChangeGesture();
    dragging = -1;
    repaint();
}

void EqView::mouseDoubleClick (const MouseEvent& e)
{
    const int b = hitHandle (e.position);
    if (b < 0)
        return;
    proc.undo.beginNewTransaction();
    for (const auto& i : { pid::eqFreq[b], pid::eqGain[b], pid::eqQ[b] })
        if (i.isNotEmpty())
            setPlain (proc.state, i, proc.presetValue (i));
    if (onTouch)
        onTouch (pid::eqGain[b]);
}

void EqView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int h = hitHandle (e.position);
    const int b = h >= 0 ? h : hover;
    if (b < 0 || eqShelf (b))
    {
        Component::mouseWheelMove (e, w);
        return;
    }
    auto* p = proc.state.getParameter (pid::eqQ[b]);
    if (p == nullptr)
        return;
    const auto now = Time::getMillisecondCounter();
    if (now - lastWheel > 600)
        proc.undo.beginNewTransaction();
    lastWheel = now;
    const float q = getPlain (proc.state, pid::eqQ[b]) * std::exp ((w.isReversed ? -1.0f : 1.0f) * w.deltaY * 1.5f);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().getRange().clipValue (q)));
    p->endChangeGesture();
    if (onTouch)
        onTouch (pid::eqQ[b]);
}

//==============================================================================
PresetBrowser::PresetBrowser (Processor& p) : proc (p) {}

void PresetBrowser::open()
{
    const auto& banks = factoryBanks();
    bank = (int) banks.size(); // USER unless the current preset is a factory one
    const int fi = proc.currentFactoryIndex();
    if (fi >= 0)
    {
        const auto& fp = factoryPresets()[(size_t) fi];
        for (int i = 0; i < (int) banks.size(); ++i)
            if (banks[(size_t) i].name == fp.bank && banks[(size_t) i].character == fp.character)
                bank = i;
    }
    rebuild();
    setVisible (true);
    toFront (false);
}

void PresetBrowser::rebuild()
{
    items.clear();
    const auto& banks = factoryBanks();
    if (bank < (int) banks.size())
    {
        const auto& fp = factoryPresets();
        for (int i = 0; i < (int) fp.size(); ++i)
            if (banks[(size_t) bank].name == fp[(size_t) i].bank && banks[(size_t) bank].character == fp[(size_t) i].character)
                items.push_back ({ fp[(size_t) i].name, i, {} });
    }
    else
    {
        userFiles = userPresetFiles();
        for (auto& f : userFiles)
            items.push_back ({ f.getFileNameWithoutExtension(), -1, f });
    }
    hoverItem = -1;
    repaint();
}

Rectangle<float> PresetBrowser::bankRect (int i) const { return { 8.0f, 52.0f + 28.0f * (float) i, 180.0f, 28.0f }; }

Rectangle<float> PresetBrowser::itemRect (int i) const
{
    const float colW = ((float) getWidth() - 212.0f) * 0.5f;
    return { 204.0f + (float) (i / 18) * (colW + 6.0f), 52.0f + 20.0f * (float) (i % 18), colW, 20.0f };
}

void PresetBrowser::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    DropShadow (Colours::black.withAlpha (0.8f), 40, { 0, 18 }).drawForRectangle (g, getLocalBounds());
    g.setColour (Colour (0xff070a0e));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Colours::white.withAlpha (0.08f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    DotMatrix::drawText (g, "PRESETS " + String ((int) factoryPresets().size() + userFiles.size()), 16.0f, 16.0f, 1.8f,
                         Colour (0xff8cc8ff), Colour (0xff0f1722), true);
    const auto cr = closeRect();
    g.setColour (theme::blue.withAlpha (0.12f));
    g.fillRoundedRectangle (cr, 4.0f);
    g.setColour (Colour (0xff8cc8ff));
    const auto cc = cr.getCentre();
    g.drawLine (cc.x - 4, cc.y - 4, cc.x + 4, cc.y + 4, 1.6f);
    g.drawLine (cc.x + 4, cc.y - 4, cc.x - 4, cc.y + 4, 1.6f);
    g.setColour (Colour (0xff16202c));
    g.fillRect (0.0f, 44.0f, r.getWidth(), 1.0f);
    g.fillRect (196.0f, 52.0f, 1.0f, r.getHeight() - 60.0f);

    const auto& banks = factoryBanks();
    const auto& fp = factoryPresets();
    const auto f12 = theme::sans (12.0f, true, 0.06f), f10 = theme::sans (10.0f, false, 0.1f);
    for (int i = 0; i <= (int) banks.size(); ++i)
    {
        const auto br = bankRect (i);
        const bool on = i == bank;
        if (on || i == hoverBank)
        {
            g.setColour (theme::blue.withAlpha (on ? 0.16f : 0.06f));
            g.fillRoundedRectangle (br, 4.0f);
        }
        String nameText = "USER", tag;
        if (i < (int) banks.size())
        {
            nameText = banks[(size_t) i].name;
            int cnt = 0;
            for (auto& p : fp)
                if (banks[(size_t) i].name == p.bank && banks[(size_t) i].character == p.character)
                    ++cnt;
            tag = StringArray { "CLASSIC", "FLUID" }[jlimit (0, 1, banks[(size_t) i].character)] + " " + String (cnt);
        }
        g.setColour (on ? Colour (0xffe2f2ff) : Colour (0xff8fb8e0));
        theme::drawTracked (g, nameText, f12, br.getX() + 10.0f, br.getY(), br.getHeight());
        theme::drawTracked (g, tag, f10, br.getX(), br.getY(), br.getHeight(), Justification::centredRight, br.getWidth() - 10.0f);
    }

    const auto f = theme::sans (12.0f);
    for (int i = 0; i < jmin (36, (int) items.size()); ++i)
    {
        const auto ir = itemRect (i);
        const bool current = (items[(size_t) i].factoryIndex >= 0 && items[(size_t) i].factoryIndex == proc.currentFactoryIndex())
                             || (items[(size_t) i].factoryIndex < 0 && proc.presetBank() == "USER"
                                 && items[(size_t) i].name == proc.presetName());
        if (current || i == hoverItem)
        {
            g.setColour (current ? theme::blue.withAlpha (0.2f) : Colours::white.withAlpha (0.05f));
            g.fillRoundedRectangle (ir, 3.0f);
        }
        g.setColour (current ? Colours::white : Colour (0xffb9d8f5));
        g.setFont (f);
        g.drawText (items[(size_t) i].name, ir.withTrimmedLeft (10.0f).withTrimmedRight (6.0f), Justification::centredLeft, true);
    }
    if (items.empty())
    {
        g.setColour (theme::textDim);
        g.setFont (f);
        g.drawText ("No user presets yet - use SAVE.", Rectangle<float> (214.0f, 56.0f, 360.0f, 20.0f), Justification::centredLeft);
    }
}

void PresetBrowser::mouseMove (const MouseEvent& e)
{
    int hi = -1, hb = -1;
    for (int i = 0; i < jmin (36, (int) items.size()); ++i)
        if (itemRect (i).contains (e.position))
            hi = i;
    for (int i = 0; i <= (int) factoryBanks().size(); ++i)
        if (bankRect (i).contains (e.position))
            hb = i;
    if (hi != hoverItem || hb != hoverBank)
    {
        hoverItem = hi;
        hoverBank = hb;
        repaint();
    }
}

void PresetBrowser::mouseExit (const MouseEvent&)
{
    hoverItem = hoverBank = -1;
    repaint();
}

void PresetBrowser::mouseDown (const MouseEvent& e)
{
    if (closeRect().contains (e.position))
    {
        if (onClose)
            onClose();
        return;
    }
    for (int i = 0; i <= (int) factoryBanks().size(); ++i)
        if (bankRect (i).contains (e.position))
        {
            bank = i;
            rebuild();
            return;
        }
    for (int i = 0; i < jmin (36, (int) items.size()); ++i)
        if (itemRect (i).contains (e.position))
        {
            const auto& it = items[(size_t) i];
            if (it.factoryIndex >= 0)
                proc.loadFactory (it.factoryIndex);
            else
                proc.loadUser (it.file);
            if (onClose)
                onClose();
            return;
        }
}
} // namespace miracle
