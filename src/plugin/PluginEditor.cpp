// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include "ui/DotMatrix.h"
#include "ui/Theme.h"

namespace miracle
{
using namespace juce;

namespace
{
    struct PageKnob
    {
        int page, group;
        const char* id;
        const char* label;
    };

    // pages: 0 EARLY, 1 LATE, 2 SHAPE (the decay curve), 3 BLOOM / ECHO, 4 EQ (the equaliser view)
    const PageKnob pageKnobs[] = {
        { 0, 0, "earlyPos", "Position" },   { 0, 0, "earlySpread", "Spread" }, { 0, 0, "earlyLead", "Lead" },
        { 0, 0, "earlyLevel", "Level" },    { 0, 0, "earlyCut", "Cut" },
        { 1, 0, "lateLevel", "Level" },     { 1, 0, "lateCut", "Cut" },
        { 1, 1, "diffusion", "Diffusion" }, { 1, 1, "density", "Density" },    { 1, 1, "motion", "Motion" },
        { 3, 0, "bassBloom", "Bass" },
        { 3, 1, "echoLevel", "Level" },     { 3, 1, "echoTime", "Time" },      { 3, 1, "echoMotion", "Motion" },
    };

    const char* const algorithmNames[2] = { "CLASSIC", "FLUID" };

    Path svgIcon (const char* d) { return Drawable::parseSVGPath (d); }

    void fillVerticalFade (Graphics& g, float x, float y0, float y1, float alpha)
    {
        ColourGradient grad (Colours::white.withAlpha (0.0f), x, y0, Colours::white.withAlpha (0.0f), x, y1, false);
        grad.addColour (0.25, Colours::white.withAlpha (alpha));
        grad.addColour (0.75, Colours::white.withAlpha (alpha));
        g.setGradientFill (grad);
        g.fillRect (x, y0, 1.0f, y1 - y0);
    }

    const Rectangle<int> displayBounds { 360, 76, 560, 120 }, meterBounds { 420, 10, 360, 34 }, logoBounds { 20, 6, 320, 44 };
} // namespace

//==============================================================================
Panel::Panel (Processor& p) : proc (p), curve (p), eqView (p), browser (p)
{
    setSize (width, height);
    auto isTouchedFn = [this] (const String& id) { return [this, id] { return touched == id; }; };

    auto addKnob = [&] (const String& id, const String& label, Knob::Kind kind, float cx, float top, int pageIndex,
                        const String& mn = {}, const String& mx = {}) {
        auto k = std::make_unique<Knob> (proc, id, label, kind, mn, mx);
        k->onTouch = [this] (const String& i) { touch (i); };
        k->isTouched = isTouchedFn (id);
        k->isBypassed = [this] { return bypassed(); };
        k->placeAt (cx, top);
        addAndMakeVisible (*k);
        knobs.push_back (std::move (k));
        pageOfKnob.push_back (pageIndex < 0 ? String() : String (pageIndex));
    };
    addKnob (pid::decay, "Decay", Knob::Kind::big, 170, 72, -1, "0.2", "25 s");
    addKnob (pid::size, "Size", Knob::Kind::small, 100, 368, -1);
    addKnob (pid::predelay, "Pre-Delay", Knob::Kind::small, 240, 368, -1);
    addKnob (pid::mix, "Mix", Knob::Kind::big, 1110, 72, -1, "DRY", "WET");
    addKnob (pid::input, "Input", Knob::Kind::small, 1040, 368, -1);
    addKnob (pid::output, "Output", Knob::Kind::small, 1180, 368, -1);
    for (auto& pk : pageKnobs)
        addKnob (pk.id, pk.label, Knob::Kind::small, 0, 368, pk.page);

    undoButton.icon = svgIcon ("M4.5 3.5 L2 6 L4.5 8.5 M2.5 6 H8.5 A3.25 3.25 0 0 1 8.5 12.5 H6");
    redoButton.icon = svgIcon ("M9.5 3.5 L12 6 L9.5 8.5 M11.5 6 H5.5 A3.25 3.25 0 0 0 5.5 12.5 H8");
    undoButton.setTooltip ("Undo");
    redoButton.setTooltip ("Redo");
    aButton.setTooltip ("Compare: settings A.");
    bButton.setTooltip ("Compare: settings B.");
    saveButton.setTooltip ("Save the current settings as a user preset.");
    bypassButton.setTooltip ("Bypass: the plugin passes the input unchanged.");
    prevButton.setTooltip ("Previous preset");
    nextButton.setTooltip ("Next preset");
    undoButton.onClick = [this] { proc.undo.undo(); flash ("UNDO"); };
    redoButton.onClick = [this] { proc.undo.redo(); flash ("REDO"); };
    for (auto* b : { &aButton, &bButton, &saveButton, &bypassButton })
        b->showLed = true;
    bypassButton.ledRed = true;
    aButton.onClick = [this] { proc.selectSlot (0); flash ("COMPARE A"); };
    bButton.onClick = [this] { proc.selectSlot (1); flash ("COMPARE B"); };
    saveButton.onClick = [this] { savePreset(); };
    bypassButton.onClick = [this] { setPlain (proc.state, pid::bypass, bypassed() ? 0.0f : 1.0f); };

    undoButton.setBounds (880, 12, 32, 28);
    redoButton.setBounds (918, 12, 32, 28);
    aButton.setBounds (968, 12, 46, 28);
    bButton.setBounds (1020, 12, 46, 28);
    saveButton.setBounds (1080, 12, 72, 28);
    bypassButton.setBounds (1160, 12, 84, 28);
    for (auto* b : { &undoButton, &redoButton, &aButton, &bButton, &saveButton, &bypassButton })
        addAndMakeVisible (*b);

    algoSwitch.setTooltip ("Classic: static fine structure - a focused, solid tail.  "
                           "Fluid: the fine structure moves from note to note - wide and alive.");
    algoSwitch.onChange = [this] (int v) {
        proc.undo.beginNewTransaction();
        setPlain (proc.state, pid::character, (float) v);
        flash (String (algorithmNames[v]) + " ALGORITHM");
    };
    algoSwitch.setValue (roundToInt (getPlain (proc.state, pid::character)), false);
    algoSwitch.setBounds (400, 226, 480, 44); // centred between the display and the tabs
    addAndMakeVisible (algoSwitch);

    const auto tabFont = theme::sans (11.0f, true, 0.16f);
    float total = 0;
    std::vector<float> widths;
    for (auto& t : tabs)
    {
        widths.push_back (GlyphArrangement::getStringWidth (tabFont, t.getButtonText()) + 8.0f);
        total += widths.back();
    }
    const float tabGap = 40.0f;
    total += tabGap * (float) (numPages - 1);
    float x = 640.0f - total * 0.5f;
    for (int i = 0; i < numPages; ++i)
    {
        tabs[i].setBounds (roundToInt (x), 300, roundToInt (widths[(size_t) i]), 30);
        tabs[i].onClick = [this, i] { setPage (i); };
        addAndMakeVisible (tabs[i]);
        x += widths[(size_t) i] + tabGap;
    }

    prevButton.setBounds (362, 78, 34, 116);
    nextButton.setBounds (884, 78, 34, 116);
    auto step = [this] (int d) {
        const int n = (int) factoryPresets().size();
        const int cur = proc.currentFactoryIndex();
        proc.loadFactory (cur < 0 ? 0 : (cur + d + n) % n);
        flash ("PRESET LOADED");
    };
    prevButton.onClick = [step] { step (-1); };
    nextButton.onClick = [step] { step (1); };
    displayArea.setBounds (396, 78, 488, 116);
    displayArea.setMouseCursor (MouseCursor::PointingHandCursor);
    displayArea.setTitle ("Preset browser");
    displayArea.setTooltip ("Open the preset browser.");
    displayArea.onClick = [this] { showBrowser (! browser.isVisible()); };
    for (Component* c : { (Component*) &prevButton, (Component*) &nextButton, (Component*) &displayArea })
        addAndMakeVisible (*c);

    curve.setBounds (370, 342, 540, 166);
    curve.onTouch = [this] (const String& i) { touch (i); };
    curve.isBypassed = [this] { return bypassed(); };
    addChildComponent (curve);

    eqView.setBounds (370, 342, 540, 166);
    eqView.onTouch = [this] (const String& i) { touch (i); };
    eqView.isBypassed = [this] { return bypassed(); };
    addChildComponent (eqView);

    browser.setBounds (340, 70, 600, 430);
    browser.onClose = [this] { showBrowser (false); };
    addChildComponent (browser);

    touched = pid::decay;
    proc.addChangeListener (this);
    setPage (0);
    updateButtons();
    startTimerHz (30);
}

Panel::~Panel()
{
    stopTimer();
    proc.removeChangeListener (this);
}

bool Panel::bypassed() const { return getPlain (proc.state, pid::bypass) > 0.5f; }

void Panel::setPage (int p)
{
    page = jlimit (0, numPages - 1, p);
    for (int i = 0; i < numPages; ++i)
        tabs[i].setToggleState (i == page, dontSendNotification);
    layoutPage();
    repaint();
}

void Panel::layoutPage()
{
    dividers.clear();
    curve.setVisible (page == 2);
    eqView.setVisible (page == 4);
    int count = 0, groups = 0;
    for (auto& pk : pageKnobs)
        if (pk.page == page)
        {
            ++count;
            groups = jmax (groups, pk.group + 1);
        }
    float cx = 640.0f - ((float) (count - 1) * 104.0f + (float) (groups - 1) * 28.0f) * 0.5f;
    int lastGroup = 0;
    for (size_t k = 0; k < knobs.size(); ++k)
    {
        if (pageOfKnob[k].isEmpty())
            continue;
        const int kp = pageOfKnob[k].getIntValue();
        knobs[k]->setVisible (kp == page);
        if (kp != page)
            continue;
        int group = 0;
        for (auto& pk : pageKnobs)
            if (knobs[k]->id == pk.id)
                group = pk.group;
        if (group != lastGroup)
        {
            dividers.push_back (cx - 104.0f + 66.0f);
            cx += 28.0f;
            lastGroup = group;
        }
        knobs[k]->placeAt (cx, 368);
        cx += 104.0f;
    }
}

void Panel::showBrowser (bool show)
{
    if (show)
        browser.open();
    else
        browser.setVisible (false);
}

void Panel::touch (const String& id)
{
    // only the value texts of the previously and newly touched knob change colour
    for (auto& k : knobs)
        if (k->id == touched || k->id == id)
            k->refreshTouched();
    touched = id;
    flashUntil = 0;
    repaint (displayBounds);
}

void Panel::flash (const String& text)
{
    flashText = text;
    flashUntil = Time::getMillisecondCounter() + 1400;
    repaint (displayBounds);
}

void Panel::changeListenerCallback (ChangeBroadcaster*)
{
    for (auto& k : knobs)
        k->refreshPresetValue();
    updateButtons();
    repaint (displayBounds);
    if (browser.isVisible())
        browser.repaint();
}

void Panel::updateButtons()
{
    aButton.setToggleState (proc.currentSlot() == 0, dontSendNotification);
    bButton.setToggleState (proc.currentSlot() == 1, dontSendNotification);
    bypassButton.setToggleState (bypassed(), dontSendNotification);
    saveButton.setToggleState (flashText == "SAVED" && Time::getMillisecondCounter() < flashUntil, dontSendNotification);
    algoSwitch.setValue (jlimit (0, 1, roundToInt (getPlain (proc.state, pid::character))), true);
    const bool noUndo = ! proc.undo.canUndo(), noRedo = ! proc.undo.canRedo();
    if (noUndo != undoButton.dimmed || noRedo != redoButton.dimmed)
    {
        undoButton.dimmed = noUndo;
        redoButton.dimmed = noRedo;
        undoButton.repaint();
        redoButton.repaint();
    }
}

String Panel::displayParamName() const
{
    if (Time::getMillisecondCounter() < flashUntil)
        return flashText;
    if (bypassed())
        return "BYPASS";
    return displayName (touched);
}

String Panel::displayParamValue() const
{
    auto text = [this] (const String& id) {
        auto* p = proc.state.getParameter (id);
        return p != nullptr ? p->getCurrentValueAsText() : String();
    };
    const auto dot = String::fromUTF8 (" \xc2\xb7 ");
    if (touched == pid::lowMult || touched == pid::lowFreq)
        return text (pid::lowMult) + dot + text (pid::lowFreq);
    if (touched == pid::highMult || touched == pid::highFreq)
        return text (pid::highMult) + dot + text (pid::highFreq);
    if (const int b = eqBandOf (touched); b >= 0)
        return text (pid::eqFreq[b]) + dot + text (pid::eqGain[b]) + (pid::eqQ[b].isNotEmpty() ? dot + text (pid::eqQ[b]) : String());
    return text (touched);
}

void Panel::timerCallback()
{
    // meters: peak level since the last tick, -48..0 dB over 24 dots, with a peak hold
    for (int k = 0; k < 4; ++k)
    {
        const float pk = proc.peaks[k].exchange (0.0f);
        const float lvl = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (pk, -100.0f) + 48.0f) / 48.0f);
        meter[k] = jmax (lvl, meter[k] - 0.05f);
        if (lvl >= peakHold[k])
        {
            peakHold[k] = lvl;
            peakAge[k] = 0;
        }
        else if (++peakAge[k] > 30)
            peakHold[k] = jmax (meter[k], peakHold[k] - 0.02f);
    }
    repaint (meterBounds);

    updateButtons();
    const bool byp = bypassed();
    if (byp != lastBypass)
    {
        lastBypass = byp;
        repaint();
    }
    const auto shown = displayParamName() + "|" + displayParamValue() + "|" + proc.presetName() + "|" + String ((int) proc.isEdited())
                       + String (proc.currentSlot()) + String (getPlain (proc.state, pid::character));
    if (shown != shownDisplay)
    {
        shownDisplay = shown;
        repaint (displayBounds);
    }
}

void Panel::savePreset()
{
    auto* w = new AlertWindow ("Save preset", "Name of the user preset:", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.presetName());
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    SafePointer<Panel> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int result) {
                            if (result != 1 || safe == nullptr)
                                return;
                            safe->flash (safe->proc.saveUser (w->getTextEditorContents ("name")) ? "SAVED" : "SAVE FAILED");
                        }),
                        true);
}

void Panel::paint (Graphics& g)
{
    // background: graphite with a light top and a faint blue glow behind the display
    {
        ColourGradient grad (Colour (0xff2b2f36), 640.0f, 0.0f, Colour (0xff141518), 640.0f + 1536.0f, 0.0f, true);
        grad.addColour (0.58, Colour (0xff1c1e22));
        FillType ft (grad);
        ft.transform = AffineTransform::scale (1.0f, 468.0f / 1536.0f, 640.0f, 0.0f);
        g.setFillType (ft);
        g.fillRect (getLocalBounds());
        ColourGradient glow (Colour (0xff3c8cff).withAlpha (0.07f), 640.0f, 104.0f, Colour (0xff3c8cff).withAlpha (0.0f),
                             640.0f + 576.0f, 104.0f, true);
        FillType gt (glow);
        gt.transform = AffineTransform::scale (1.0f, 182.0f / 576.0f, 640.0f, 104.0f);
        g.setFillType (gt);
        g.fillRect (getLocalBounds());
    }

    // top bar
    g.setGradientFill (ColourGradient (Colour (0xff1f2227), 0, 0, Colour (0xff191b1f), 0, 52, false));
    g.fillRect (0, 0, width, 52);
    g.setColour (Colour (0xff0b0c0e));
    g.fillRect (0, 52, width, 1);
    g.setColour (Colours::white.withAlpha (0.035f));
    g.fillRect (0, 53, width, 1);

    // The meters repaint 30 times a second and the display on every change: skip the expensive parts
    // (text layout, thousands of dot matrix dots) whenever they lie outside the area being repainted.
    if (g.clipRegionIntersects (logoBounds))
    {
        const auto logoFont = theme::logo (21.0f);
        g.setColour (Colour (0xffe4e7eb));
        const float lw = theme::drawTracked (g, "MIRACLE", logoFont, 36.0f, 12.0f, 28.0f);
        g.setColour (bypassed() ? theme::blueDim : theme::blue);
        theme::drawTracked (g, "7", logoFont, 36.0f + lw, 12.0f, 28.0f);
    }

    // meters
    if (g.clipRegionIntersects (meterBounds))
    {
        const auto lf = theme::sans (10.0f, true, 0.14f);
        auto dots = [&] (float x0, float y, int k) {
            const int n = roundToInt (meter[k] * 24.0f), pi = roundToInt (peakHold[k] * 24.0f) - 1;
            for (int i = 0; i < 24; ++i)
            {
                const bool on = i < n, top = i >= 21;
                Colour c = on ? (top ? Colour (0xffff6a55) : theme::blue) : Colour (0xff232c37);
                if (i == pi && i >= n)
                    c = top ? Colour (0xffff8a78) : Colour (0xffdff1ff);
                const auto r = Rectangle<float> (x0 + i * 5.0f, y, 3.0f, 3.0f);
                if (on || (i == pi && i >= n))
                {
                    g.setColour (c.withAlpha (0.3f));
                    g.fillEllipse (r.expanded (1.5f));
                }
                g.setColour (c);
                g.fillEllipse (r);
            }
        };
        g.setColour (theme::textDim);
        const float inW = theme::drawTracked (g, "IN", lf, 430.0f, 14.0f, 24.0f);
        dots (430.0f + inW + 12.0f, 21.0f, 0);
        dots (430.0f + inW + 12.0f, 27.0f, 1);
        const float outX = 430.0f + inW + 12.0f + 120.0f + 20.0f;
        g.setColour (theme::textDim);
        const float outW = theme::drawTracked (g, "OUT", lf, outX, 14.0f, 24.0f);
        dots (outX + outW + 12.0f, 21.0f, 2);
        dots (outX + outW + 12.0f, 27.0f, 3);
    }

    // column dividers
    fillVerticalFade (g, 330.0f, 76.0f, 490.0f, 0.07f);
    fillVerticalFade (g, 950.0f, 76.0f, 490.0f, 0.07f);

    // preset display
    if (g.clipRegionIntersects (displayBounds))
    {
        theme::drawScreen (g, displayBounds.toFloat());
        const int fi = proc.currentFactoryIndex();
        String pos = "--";
        if (fi >= 0)
        {
            const auto& fp = factoryPresets();
            int idx = 0, cnt = 0;
            for (int i = 0; i < (int) fp.size(); ++i)
                if (String (fp[(size_t) i].bank) == fp[(size_t) fi].bank && fp[(size_t) i].character == fp[(size_t) fi].character)
                {
                    ++cnt;
                    if (i <= fi)
                        ++idx;
                }
            pos = String (idx).paddedLeft ('0', 2) + "/" + String (cnt).paddedLeft ('0', 2);
        }
        const auto dot = String::fromUTF8 (" \xc2\xb7 ");
        const int algo = jlimit (0, 1, roundToInt (getPlain (proc.state, pid::character)));
        const auto left = proc.presetBank() + dot + algorithmNames[algo];
        const auto right = (proc.isEdited() ? "EDIT  " : "") + String (proc.currentSlot() == 0 ? "A" : "B") + "  " + pos;
        const Colour off (0xff0a1119);
        const float x0 = 406.0f, x1 = 874.0f, small = 1.6f;
        DotMatrix::drawText (g, left, x0, 94.0f, small, Colour (0xff5da6ee), off, true);
        DotMatrix::drawText (g, right, x1 - DotMatrix::textWidth (right, small), 94.0f, small, Colour (0xff5da6ee), off, true);
        const auto name = proc.presetName();
        const float pitch = jmin (3.8f, (x1 - x0) / jmax (1.0f, 6.0f * (float) name.length()));
        DotMatrix::drawText (g, name, x0, 120.0f + (3.8f - pitch) * 4.0f, pitch, Colour (0xffa6d5ff), off, true);
        const auto pn = displayParamName(), pv = displayParamValue();
        DotMatrix::drawText (g, pn, x0, 170.0f, small, Colour (0xff72b8f7), off, true);
        DotMatrix::drawText (g, pv, x1 - DotMatrix::textWidth (pv, small), 170.0f, small, Colour (0xff72b8f7), off, true);
    }

    // tab line and group dividers
    g.setColour (Colour (0xff2a2e35));
    g.fillRect (380, 330, 520, 1);
    for (float x : dividers)
        fillVerticalFade (g, x, 380.0f, 480.0f, 0.08f);
}

//==============================================================================
Editor::Editor (Processor& p) : AudioProcessorEditor (p), panel (p)
{
    // tooltips in the panel's colours
    lookAndFeel.setColour (TooltipWindow::backgroundColourId, Colour (0xff15181c));
    lookAndFeel.setColour (TooltipWindow::textColourId, Colour (0xffc9d1db));
    lookAndFeel.setColour (TooltipWindow::outlineColourId, Colour (0xff2e4a66));
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (640, 260, 1920, 780);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) Panel::width / (double) Panel::height);
    setSize (Panel::width, Panel::height);
}

Editor::~Editor() { setLookAndFeel (nullptr); }

void Editor::resized()
{
    const float s = (float) getWidth() / (float) Panel::width;
    panel.setBounds (0, 0, Panel::width, Panel::height);
    panel.setTransform (AffineTransform::scale (s));
}
} // namespace miracle
