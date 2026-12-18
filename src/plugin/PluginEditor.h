// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "ui/Widgets.h"

namespace miracle
{
class Processor;

/** The 1280 x 520 graphite panel; the editor scales it. */
class Panel : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit Panel (Processor& p);
    ~Panel() override;

    void paint (juce::Graphics&) override;
    void resized() override {}

    void setPage (int page);
    void showBrowser (bool show);

    static constexpr int width = 1280, height = 520;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void touch (const juce::String& id);
    void flash (const juce::String& text);
    void layoutPage();
    void updateButtons();
    void savePreset();
    juce::String displayParamName() const;
    juce::String displayParamValue() const;
    bool bypassed() const;

    Processor& proc;
    std::vector<std::unique_ptr<Knob>> knobs;     // all knobs; page knobs are shown per page
    std::vector<juce::String> pageOfKnob;        // "" = always visible
    PillButton undoButton { "Undo" }, redoButton { "Redo" }, aButton { "A" }, bButton { "B" }, saveButton { "SAVE" },
        bypassButton { "BYPASS" };
    AlgorithmSwitch algoSwitch;
    static constexpr int numPages = 5;
    TabButton tabs[numPages] { TabButton ("EARLY"), TabButton ("LATE"), TabButton ("SHAPE"), TabButton ("BLOOM / ECHO"),
                               TabButton ("EQ") };
    ArrowButton prevButton { "Previous preset", false }, nextButton { "Next preset", true };
    struct ClickArea : juce::Component, juce::SettableTooltipClient
    {
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (onClick && getLocalBounds().contains (e.getPosition()))
                onClick();
        }
    } displayArea;
    CurveView curve;
    EqView eqView;
    PresetBrowser browser;

    int page = 0;
    std::vector<float> dividers; // x of the group dividers on the current page
    juce::String touched;
    juce::String flashText;
    juce::uint32 flashUntil = 0;
    juce::String shownDisplay; // to repaint the display only on changes
    float meter[4] {}, peakHold[4] {};
    int peakAge[4] {};
    bool lastBypass = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Panel)
};

class Editor : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor& p);
    ~Editor() override;
    void resized() override;
    Panel& getPanel() { return panel; }

private:
    juce::LookAndFeel_V4 lookAndFeel;
    Panel panel;
    juce::TooltipWindow tooltips { this, 700 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
} // namespace miracle
