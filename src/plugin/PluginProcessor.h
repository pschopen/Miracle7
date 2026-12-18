// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include "dsp/Engine.h"
#include "dsp/WetEq.h"

namespace miracle
{
class Processor : public juce::AudioProcessor,
                  public juce::ChangeBroadcaster,
                  private juce::AudioProcessorValueTreeState::Listener
{
public:
    Processor();
    ~Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Miracle7"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 25.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return juce::jmax (0, program); }
    void setCurrentProgram (int index) override { loadFactory (index); }
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    // presets (message thread); every change is announced with sendChangeMessage()
    void loadFactory (int index);
    bool loadUser (const juce::File& file);
    bool saveUser (const juce::String& name);
    void selectSlot (int slot); // A/B compare
    int currentSlot() const { return slot; }
    int currentFactoryIndex() const { return program; }
    juce::String presetName() const { return name; }
    juce::String presetBank() const { return bank; }
    bool isEdited() const { return edited.load(); }
    /** The value the parameter has in the loaded preset (double click on a control returns to it); the default for
        settings a preset does not hold (mix, gains). */
    float presetValue (const juce::String& id) const;

    juce::AudioProcessorValueTreeState state;
    juce::UndoManager undo;

    // peak levels since the last read (UI thread reads and resets): in L, in R, out L, out R
    std::atomic<float> peaks[4] {};

private:
    void parameterChanged (const juce::String& id, float) override;
    void storePresetInfo (juce::ValueTree& tree) const;
    void restorePresetInfo (const juce::ValueTree& tree);
    void capturePresetValues();
    void updateEq();

    miracle::Engine engine;
    miracle::WetEq eq;
    juce::ValueTree presetValues { "PRESETVALUES" };
    std::atomic<bool> paramsDirty { true }, edited { false };
    bool applyingPreset = false;
    int samplesSinceUpdate = 0, minUpdateSamples = 1440;
    juce::AudioBuffer<float> dry, wet;
    juce::SmoothedValue<float> mixS, inS, outS, bypassS;

    int program = -1;
    juce::String name { "Init" }, bank { "INIT" };
    int slot = 0;
    juce::ValueTree slots[2];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
} // namespace miracle
