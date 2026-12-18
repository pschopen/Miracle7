// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Factory presets (plain settings of the controls) and user presets (XML files).
#pragma once

#include <JuceHeader.h>

namespace miracle
{
struct FactoryPreset
{
    const char* bank;
    const char* name;
    int character;
    float decay, lowMult, lowFreq, highMult, highFreq, size, diffusion, density, motion, predelay, lateCut, earlyCut,
        earlyDb, lateDb, bassDb, echoDb, echoMs, echoMotion;
    float earlyFocus, earlyLead, earlySpread;
};

const std::vector<FactoryPreset>& factoryPresets();

/** Banks in browser order: name and algorithm (0 Classic, 1 Fluid). */
struct Bank
{
    juce::String name;
    int character;
};
const std::vector<Bank>& factoryBanks();

void applyFactoryPreset (juce::AudioProcessorValueTreeState& state, const FactoryPreset& p);

juce::File userPresetFolder();
juce::Array<juce::File> userPresetFiles();
bool writeUserPreset (const juce::AudioProcessorValueTreeState& state, const juce::File& file);
bool readUserPreset (juce::AudioProcessorValueTreeState& state, const juce::File& file);
} // namespace miracle
