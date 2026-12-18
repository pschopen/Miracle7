// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"
#include "Presets.h"

namespace miracle
{
using namespace juce;

namespace
{
    // The engine's levels are only relative (early / late); this trim sets the absolute wet level.
    const float wetTrim = Decibels::decibelsToGain (-32.0f);

    // mix law: the dry stays at full level up to 50 %, the wet from 50 % on; the other side fades as (2x)^1.5
    float mixCurve (float x) { x = jlimit (0.0f, 1.0f, 2.0f * x); return x * std::sqrt (x); }
    float mixDry (float m) { return m <= 0.5f ? 1.0f : mixCurve (1.0f - m); }
    float mixWet (float m) { return m >= 0.5f ? 1.0f : mixCurve (m); }
}

Processor::Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      state (*this, &undo, "MIRACLE7", createParameterLayout())
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            state.addParameterListener (r->getParameterID(), this);

    // start on the first hall
    const auto& fp = factoryPresets();
    for (int i = 0; i < (int) fp.size(); ++i)
        if (String (fp[(size_t) i].bank) == "HALLS" && fp[(size_t) i].character == 0)
        {
            loadFactory (i);
            break;
        }
    undo.clearUndoHistory();
}

Processor::~Processor()
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            state.removeParameterListener (r->getParameterID(), this);
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() && (in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
}

void Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, jmax (16, samplesPerBlock));
    updateEq();
    eq.prepare (sampleRate);
    engine.setParams (engineParams (state));
    paramsDirty = false;
    minUpdateSamples = roundToInt (0.03 * sampleRate);
    samplesSinceUpdate = minUpdateSamples;
    dry.setSize (2, jmax (16, samplesPerBlock));
    wet.setSize (2, jmax (16, samplesPerBlock));
    for (auto* s : { &mixS, &inS, &outS, &bypassS })
        s->reset (sampleRate, 0.03);
    mixS.setCurrentAndTargetValue (getPlain (state, pid::mix) / 100.0f);
    inS.setCurrentAndTargetValue (Decibels::decibelsToGain (getPlain (state, pid::input)));
    outS.setCurrentAndTargetValue (Decibels::decibelsToGain (getPlain (state, pid::output)));
    bypassS.setCurrentAndTargetValue (getPlain (state, pid::bypass) > 0.5f ? 1.0f : 0.0f);
}

void Processor::parameterChanged (const String& id, float)
{
    if (id == pid::mix || id == pid::input || id == pid::output || id == pid::bypass)
        return;
    if (eqBandOf (id) >= 0)
    {
        if (! applyingPreset)
            edited = true;
        return; // the equaliser follows every block, the engine needs no new design
    }
    paramsDirty = true;
    if (! applyingPreset)
        edited = true;
}

void Processor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    if (n == 0)
        return;
    // new settings redesign the networks (a few ms): at most every 30 ms while a control moves
    samplesSinceUpdate += n;
    if (samplesSinceUpdate >= minUpdateSamples && paramsDirty.exchange (false))
    {
        engine.setParams (engineParams (state));
        samplesSinceUpdate = 0;
    }

    dry.setSize (2, n, false, false, true);
    wet.setSize (2, n, false, false, true);
    for (int c = 0; c < 2; ++c)
        dry.copyFrom (c, 0, buffer, jmin (c, jmax (0, numIn - 1)), 0, n);

    mixS.setTargetValue (getPlain (state, pid::mix) / 100.0f);
    inS.setTargetValue (Decibels::decibelsToGain (getPlain (state, pid::input)));
    outS.setTargetValue (Decibels::decibelsToGain (getPlain (state, pid::output)));
    bypassS.setTargetValue (getPlain (state, pid::bypass) > 0.5f ? 1.0f : 0.0f);

    auto* dl = dry.getWritePointer (0);
    auto* dr = dry.getWritePointer (1);
    float pin[2] = { 0, 0 };
    // keep the untouched input in the output buffer for the bypass crossfade
    for (int c = 0; c < 2; ++c)
        if (c >= numIn)
            buffer.copyFrom (c, 0, buffer, 0, 0, n);
    for (int i = 0; i < n; ++i)
    {
        const float g = inS.getNextValue();
        dl[i] *= g;
        dr[i] *= g;
        pin[0] = jmax (pin[0], std::abs (dl[i]));
        pin[1] = jmax (pin[1], std::abs (dr[i]));
    }

    auto* wl = wet.getWritePointer (0);
    auto* wr = wet.getWritePointer (1);
    engine.process (dl, dr, wl, wr, n);
    updateEq();
    eq.process (wl, wr, n);

    auto* ol = buffer.getWritePointer (0);
    auto* orr = buffer.getWritePointer (1);
    float pout[2] = { 0, 0 };
    for (int i = 0; i < n; ++i)
    {
        const float m = mixS.getNextValue(), g = outS.getNextValue(), b = bypassS.getNextValue();
        const float gd = mixDry (m) * g, gw = mixWet (m) * wetTrim * g;
        const float l = dl[i] * gd + wl[i] * gw;
        const float r = dr[i] * gd + wr[i] * gw;
        ol[i] = b * ol[i] + (1.0f - b) * l;
        orr[i] = b * orr[i] + (1.0f - b) * r;
        pout[0] = jmax (pout[0], std::abs (ol[i]));
        pout[1] = jmax (pout[1], std::abs (orr[i]));
    }
    for (int c = 2; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);

    const float vals[4] = { pin[0], pin[1], pout[0], pout[1] };
    for (int k = 0; k < 4; ++k)
    {
        float prev = peaks[k].load();
        while (vals[k] > prev && ! peaks[k].compare_exchange_weak (prev, vals[k])) {}
    }
}

void Processor::updateEq()
{
    for (int b = 0; b < 5; ++b)
        eq.set (b, getPlain (state, pid::eqFreq[b]), getPlain (state, pid::eqGain[b]),
                pid::eqQ[b].isNotEmpty() ? getPlain (state, pid::eqQ[b]) : 0.7f);
}

void Processor::capturePresetValues()
{
    presetValues = ValueTree ("PRESETVALUES");
    for (const auto& id : soundParameterIds())
        presetValues.setProperty (id, getPlain (state, id), nullptr);
}

float Processor::presetValue (const String& id) const
{
    if (presetValues.hasProperty (id))
        return (float) presetValues.getProperty (id);
    if (auto* p = state.getParameter (id))
        return p->convertFrom0to1 (p->getDefaultValue());
    return 0.0f;
}

AudioProcessorParameter* Processor::getBypassParameter() const { return state.getParameter (pid::bypass); }

AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

int Processor::getNumPrograms() { return (int) factoryPresets().size(); }

const String Processor::getProgramName (int index)
{
    const auto& fp = factoryPresets();
    if (index < 0 || index >= (int) fp.size())
        return {};
    return String (fp[(size_t) index].bank) + " - " + fp[(size_t) index].name;
}

void Processor::loadFactory (int index)
{
    const auto& fp = factoryPresets();
    if (index < 0 || index >= (int) fp.size())
        return;
    undo.beginNewTransaction ("Preset");
    applyingPreset = true;
    applyFactoryPreset (state, fp[(size_t) index]);
    applyingPreset = false;
    program = index;
    name = fp[(size_t) index].name;
    bank = fp[(size_t) index].bank;
    edited = false;
    capturePresetValues();
    sendChangeMessage();
}

bool Processor::loadUser (const File& file)
{
    undo.beginNewTransaction ("Preset");
    applyingPreset = true;
    const bool ok = readUserPreset (state, file);
    applyingPreset = false;
    if (ok)
    {
        program = -1;
        name = file.getFileNameWithoutExtension();
        bank = "USER";
        edited = false;
        capturePresetValues();
    }
    sendChangeMessage();
    return ok;
}

bool Processor::saveUser (const String& presetName)
{
    const auto clean = File::createLegalFileName (presetName.trim());
    if (clean.isEmpty())
        return false;
    const auto file = userPresetFolder().getChildFile (clean + ".miracle7preset");
    if (! writeUserPreset (state, file))
        return false;
    program = -1;
    name = clean;
    bank = "USER";
    edited = false;
    capturePresetValues();
    sendChangeMessage();
    return true;
}

void Processor::storePresetInfo (ValueTree& tree) const
{
    tree.setProperty ("presetName", name, nullptr);
    tree.setProperty ("presetBank", bank, nullptr);
    tree.setProperty ("program", program, nullptr);
    tree.setProperty ("edited", edited.load(), nullptr);
    tree.removeChild (tree.getChildWithName (presetValues.getType()), nullptr);
    tree.appendChild (presetValues.createCopy(), nullptr);
}

void Processor::restorePresetInfo (const ValueTree& tree)
{
    name = tree.getProperty ("presetName", name).toString();
    bank = tree.getProperty ("presetBank", bank).toString();
    program = (int) tree.getProperty ("program", program);
    edited = (bool) tree.getProperty ("edited", false);
    const auto pv = tree.getChildWithName (presetValues.getType());
    if (pv.isValid())
        presetValues = pv.createCopy();
    else
        capturePresetValues(); // older state: the current settings stand for the preset
}

void Processor::selectSlot (int newSlot)
{
    newSlot = jlimit (0, 1, newSlot);
    if (newSlot == slot)
        return;
    auto current = state.copyState();
    storePresetInfo (current);
    slots[slot] = current;
    slot = newSlot;
    if (slots[slot].isValid())
    {
        undo.beginNewTransaction ("Compare");
        applyingPreset = true;
        state.replaceState (slots[slot].createCopy());
        applyingPreset = false;
        restorePresetInfo (slots[slot]);
    }
    paramsDirty = true;
    sendChangeMessage();
}

void Processor::getStateInformation (MemoryBlock& destData)
{
    auto tree = state.copyState();
    storePresetInfo (tree);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void Processor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            const auto tree = ValueTree::fromXml (*xml);
            applyingPreset = true;
            state.replaceState (tree);
            applyingPreset = false;
            restorePresetInfo (tree);
            paramsDirty = true;
            sendChangeMessage();
        }
}
} // namespace miracle

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new miracle::Processor(); }
