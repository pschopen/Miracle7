// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Presets.h"
#include "Parameters.h"

namespace miracle
{
using namespace juce;

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> presets {
#include "FactoryPresets.inc"
    };
    return presets;
}

const std::vector<Bank>& factoryBanks()
{
    static const std::vector<Bank> banks { { "HALLS", 0 },  { "HALLS", 1 },    { "ROOMS", 0 },    { "ROOMS", 1 },
                                           { "CHAMBERS", 0 }, { "PLATES", 0 },  { "PLATES", 1 },   { "SPACES", 0 },
                                           { "SPACES", 1 }, { "AMBIENCE", 0 } };
    return banks;
}

namespace
{
    void setDefault (AudioProcessorValueTreeState& s, const String& id)
    {
        if (auto* p = s.getParameter (id))
            setPlain (s, id, p->convertFrom0to1 (p->getDefaultValue()));
    }
} // namespace

void applyFactoryPreset (AudioProcessorValueTreeState& s, const FactoryPreset& p)
{
    // factory presets leave the equaliser flat
    for (int b = 0; b < 5; ++b)
        for (const auto& id : { pid::eqFreq[b], pid::eqGain[b], pid::eqQ[b] })
            if (id.isNotEmpty())
                setDefault (s, id);
    setPlain (s, pid::character, (float) p.character);
    setPlain (s, pid::decay, p.decay);
    setPlain (s, pid::lowMult, p.lowMult);
    setPlain (s, pid::lowFreq, p.lowFreq);
    setPlain (s, pid::highMult, p.highMult);
    setPlain (s, pid::highFreq, p.highFreq);
    setPlain (s, pid::size, p.size * 100.0f);
    setPlain (s, pid::diffusion, p.diffusion * 10.0f);
    setPlain (s, pid::density, p.density * 10.0f);
    setPlain (s, pid::motion, p.motion * 10.0f);
    setPlain (s, pid::predelay, p.predelay);
    setPlain (s, pid::lateCut, p.lateCut);
    setPlain (s, pid::earlyCut, p.earlyCut);
    setPlain (s, pid::earlyLevel, p.earlyDb);
    setPlain (s, pid::lateLevel, p.lateDb);
    setPlain (s, pid::bass, p.bassDb);
    setPlain (s, pid::echoLevel, p.echoDb);
    setPlain (s, pid::echoTime, p.echoMs);
    setPlain (s, pid::echoMotion, p.echoMotion * 10.0f);
    setPlain (s, pid::earlyPos, p.earlyFocus);
    setPlain (s, pid::earlyLead, p.earlyLead);
    setPlain (s, pid::earlySpread, p.earlySpread);
}

File userPresetFolder()
{
#if JUCE_MAC
    return File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Library/Audio/Presets/Miracle7");
#else
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Miracle7/Presets");
#endif
}

Array<File> userPresetFiles()
{
    auto files = userPresetFolder().findChildFiles (File::findFiles, false, "*.miracle7preset");
    files.sort();
    return files;
}

bool writeUserPreset (const AudioProcessorValueTreeState& s, const File& file)
{
    XmlElement xml ("MIRACLE7PRESET");
    xml.setAttribute ("version", 1);
    for (const auto& id : soundParameterIds())
    {
        auto* e = xml.createNewChildElement ("PARAM");
        e->setAttribute ("id", id);
        e->setAttribute ("value", (double) getPlain (s, id));
    }
    return file.getParentDirectory().createDirectory().wasOk() && xml.writeTo (file);
}

bool readUserPreset (AudioProcessorValueTreeState& s, const File& file)
{
    auto xml = parseXML (file);
    if (xml == nullptr || ! xml->hasTagName ("MIRACLE7PRESET"))
        return false;
    StringArray missing (soundParameterIds()); // settings a preset does not hold (older files) take their defaults
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id");
        if (soundParameterIds().contains (id))
        {
            setPlain (s, id, (float) e->getDoubleAttribute ("value"));
            missing.removeString (id);
        }
    }
    for (const auto& id : missing)
        setDefault (s, id);
    return true;
}
} // namespace miracle
