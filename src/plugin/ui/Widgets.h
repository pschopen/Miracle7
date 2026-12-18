// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Controls of the graphite panel.
#pragma once

#include <JuceHeader.h>

namespace miracle
{
class Processor;

/** A parameter's value as text; a click opens a field to type a new value (units optional). */
class ValueField : public juce::Component, public juce::SettableTooltipClient
{
public:
    ValueField (Processor& p, const juce::String& paramId);
    ~ValueField() override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void resized() override;

    float fontSize = 13.0f;
    juce::Justification justification = juce::Justification::centred;
    std::function<juce::Colour()> colour;
    std::function<void (const juce::String&)> onTouch;

private:
    void startEdit();
    void endEdit (bool commit);
    bool editing = false;

    Processor& proc;
    const juce::String id;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::TextEditor> editor;
};

/** Rotary control with LED ring, label above and value below. Positioned by its centre x and top y. */
class Knob : public juce::Component
{
public:
    enum class Kind { big, small };

    Knob (Processor& p, const juce::String& paramId, const juce::String& label, Kind kind,
          const juce::String& minText = {}, const juce::String& maxText = {});
    ~Knob() override;

    void placeAt (float centreX, float top);
    void paint (juce::Graphics&) override;
    void resized() override;
    /** Double click returns to the loaded preset's value: call after preset changes. */
    void refreshPresetValue();
    /** Repaints the value text, whose colour shows whether this knob is the touched one. */
    void refreshTouched();

    const juce::String id;
    std::function<void (const juce::String&)> onTouch;
    std::function<bool()> isTouched, isBypassed;

    static constexpr int bigSize = 220, bigKnob = 160, smallSize = 76, smallKnob = 54;

private:
    struct Dial : juce::Slider
    {
        Knob& owner;
        explicit Dial (Knob& o) : owner (o) {}
        void paint (juce::Graphics&) override;
        void resized() override { body = {}; }
        juce::Image body; // cached knob body (shadow, collar, cap) at bodyScale physical pixels per point
        float bodyScale = 0.0f;
    };

    Processor& proc;
    juce::String label, minText, maxText;
    Kind kind;
    Dial dial { *this };
    ValueField valueField;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    juce::RangedAudioParameter* param = nullptr;

    int dialSize() const { return kind == Kind::big ? bigSize : smallSize; }
    int labelHeight() const { return kind == Kind::big ? 18 : 16; }
    int gap() const { return kind == Kind::big ? 10 : 6; }
};

/** Pill button of the top bar style, with an optional LED, algorithm pictogram or icon path. */
class PillButton : public juce::Button
{
public:
    explicit PillButton (const juce::String& text) : juce::Button (text) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    bool showLed = false, ledRed = false, dimmed = false;
    int algorithm = -1;   // pictogram instead of the LED
    juce::Path icon;      // icon instead of text (undo / redo)
};

/** Algorithm selector in the look of the main display: a small screen with the algorithm's name in the dot
    matrix font and arrows left and right. Clicking an arrow or the name switches between Classic and Fluid. */
class AlgorithmSwitch : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    AlgorithmSwitch();
    std::function<void (int)> onChange; // called with 0 (Classic) or 1 (Fluid) when the user switches
    void setValue (int v, bool animate);
    int getValue() const { return value; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void resized() override;

private:
    void timerCallback() override;
    void drawLayer (juce::Graphics&, int layer, juce::Colour colour, int hot) const; // 0 arrows, 1 Classic, 2 Fluid
    juce::Image glow[3];                      // blurred layers, rendered once at a low resolution
    juce::Rectangle<float> screen() const;
    int zoneAt (juce::Point<float> p) const; // 0 left arrow, 1 right arrow, 2 name, -1 outside
    int value = 0, hover = -1;
    float pos = 0.0f;                         // cross fade 0 (Classic) .. 1 (Fluid)
};

/** Page tab: text with an underline when selected. */
class TabButton : public juce::Button
{
public:
    explicit TabButton (const juce::String& text) : juce::Button (text) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

/** Chevron for the preset display. */
class ArrowButton : public juce::Button
{
public:
    ArrowButton (const juce::String& name, bool right) : juce::Button (name), pointsRight (right) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    bool pointsRight;
};

/** Reverb time over frequency with draggable low and high shelf points. */
class CurveView : public juce::Component,
                  public juce::SettableTooltipClient,
                  private juce::AudioProcessorValueTreeState::Listener,
                  private juce::AsyncUpdater
{
public:
    explicit CurveView (Processor& p);
    ~CurveView() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    std::function<void (const juce::String&)> onTouch;
    std::function<bool()> isBypassed;

private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }
    juce::Point<float> handlePos (bool high) const;
    int hitHandle (juce::Point<float> p) const;

    Processor& proc;
    int dragging = -1; // 0 low, 1 high
};

/** Five band equaliser of the reverb signal: response curve with a draggable point per band (frequency and
    gain; mouse wheel: Q of the peaking bands) and the band values below, which can be typed. */
class EqView : public juce::Component,
               public juce::SettableTooltipClient,
               private juce::AudioProcessorValueTreeState::Listener,
               private juce::AsyncUpdater
{
public:
    explicit EqView (Processor& p);
    ~EqView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    std::function<void (const juce::String&)> onTouch;
    std::function<bool()> isBypassed;

private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }
    juce::Point<float> handlePos (int band) const;
    int hitHandle (juce::Point<float> p) const;

    Processor& proc;
    std::vector<std::unique_ptr<ValueField>> fields;
    int dragging = -1, hover = -1;
    juce::Point<float> dragOffset;
    juce::uint32 lastWheel = 0;
};

/** Preset browser overlay: banks on the left, presets on the right. */
class PresetBrowser : public juce::Component
{
public:
    explicit PresetBrowser (Processor& p);
    void open();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    std::function<void()> onClose;

private:
    struct Item
    {
        juce::String name;
        int factoryIndex = -1;
        juce::File file;
    };
    void rebuild();
    juce::Rectangle<float> bankRect (int i) const;
    juce::Rectangle<float> itemRect (int i) const;
    juce::Rectangle<float> closeRect() const { return { (float) getWidth() - 38.0f, 10.0f, 28.0f, 26.0f }; }

    Processor& proc;
    int bank = 0; // index into factoryBanks(), or the last entry = USER
    std::vector<Item> items;
    juce::Array<juce::File> userFiles;
    int hoverItem = -1, hoverBank = -1;
};
} // namespace miracle
