// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Plugin parameters: ids, ranges, value texts and the mapping to the engine.
#pragma once

#include <JuceHeader.h>
#include "dsp/Engine.h"

namespace miracle
{
namespace pid
{
    inline const juce::String character { "character" }, decay { "decay" }, size { "size" }, predelay { "predelay" },
        mix { "mix" }, input { "input" }, output { "output" }, earlyLevel { "earlyLevel" }, earlyCut { "earlyCut" },
        earlyPos { "earlyPos" }, earlySpread { "earlySpread" }, earlyLead { "earlyLead" }, lateLevel { "lateLevel" }, lateCut { "lateCut" }, lowMult { "lowMult" },
        lowFreq { "lowFreq" }, highMult { "highMult" }, highFreq { "highFreq" }, diffusion { "diffusion" },
        density { "density" }, motion { "motion" }, bass { "bassBloom" }, echoLevel { "echoLevel" },
        echoTime { "echoTime" }, echoMotion { "echoMotion" }, bypass { "bypass" };
    // equaliser on the reverb signal: band 0 low shelf, 1..3 peaking (with Q), 4 high shelf
    inline const juce::String eqFreq[5] { "eq1Freq", "eq2Freq", "eq3Freq", "eq4Freq", "eq5Freq" },
        eqGain[5] { "eq1Gain", "eq2Gain", "eq3Gain", "eq4Gain", "eq5Gain" }, eqQ[5] { {}, "eq2Q", "eq3Q", "eq4Q", {} };
} // namespace pid

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Ids of the parameters that a preset stores (everything that shapes the reverb, not mix, gains or bypass). */
const juce::StringArray& soundParameterIds();

/** The engine's settings for the current parameter values. */
miracle::Params engineParams (const juce::AudioProcessorValueTreeState& state);

/** Typed text to a plain value of the parameter (units optional); false if the text holds no value. */
bool parseTyped (const juce::String& id, const juce::String& text, float& value);

/** Short description of what the parameter does. */
juce::String parameterTooltip (const juce::String& id);

/** Equaliser band (0..4) of an equaliser parameter, else -1. */
int eqBandOf (const juce::String& id);

/** Upper case name for the display ("EARLY LEVEL"). */
juce::String displayName (const juce::String& id);

/** Sets a parameter from a plain value, as one host gesture. */
void setPlain (juce::AudioProcessorValueTreeState& state, const juce::String& id, float value);
float getPlain (const juce::AudioProcessorValueTreeState& state, const juce::String& id);
} // namespace miracle
