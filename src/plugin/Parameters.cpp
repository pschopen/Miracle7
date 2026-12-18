// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Parameters.h"
#include "dsp/Model.h"

namespace miracle
{
using namespace juce;

namespace
{
    NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float a, float b, float t) { return a * std::pow (b / a, t); },
                 [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
                 {} };
    }

    NormalisableRange<float> linRange (float lo, float hi, float centre = 0.0f)
    {
        NormalisableRange<float> r (lo, hi);
        if (centre > lo && centre < hi)
            r.setSkewForCentre (centre);
        return r;
    }

    enum class Unit { seconds, percent, millis, decibel, decibelOff, hertz, multiplier, tenth, cluster, q };

    String decibel (float v) { return (v > 0.05f ? "+" : "") + String (v, 1) + " dB"; }
    String hertz (float v) { return v < 1000.0f ? String (roundToInt (v)) + " Hz" : String (v / 1000.0f, v < 10000.0f ? 2 : 1) + " kHz"; }
    // early position: shown as the onset of the cluster it points at
    String clusterTime (float v)
    {
        const auto& m = miracle::model::earlyGen();
        const int n = juce::jlimit (0, miracle::EarlyGenModel::kClusters - 2, (int) std::floor (v));
        const double t0 = miracle::model::clusterMs (m, n), t1 = miracle::model::clusterMs (m, n + 1);
        const double t = t0 + (t1 - t0) * juce::jlimit (0.0, 1.0, (double) v - n);
        return String (roundToInt (t)) + " ms";
    }
    float clusterFromMs (float ms)
    {
        const auto& m = miracle::model::earlyGen();
        for (int n = 0; n < miracle::EarlyGenModel::kClusters - 1; ++n)
        {
            const double t0 = miracle::model::clusterMs (m, n), t1 = miracle::model::clusterMs (m, n + 1);
            if (ms <= t1 || n == miracle::EarlyGenModel::kClusters - 2)
                return (float) n + (float) jlimit (0.0, 1.0, (ms - t0) / jmax (1e-6, t1 - t0));
        }
        return 0.0f;
    }

    String format (Unit u, float v)
    {
        switch (u)
        {
            case Unit::seconds: return String (v, v < 10.0f ? 2 : 1) + " s";
            case Unit::percent: return String (roundToInt (v)) + " %";
            case Unit::millis: return String (roundToInt (v)) + " ms";
            case Unit::decibel: return decibel (v);
            case Unit::decibelOff: return v <= -59.5f ? String ("Off") : decibel (v);
            case Unit::hertz: return hertz (v);
            case Unit::multiplier: return String::fromUTF8 ("\xc3\x97") + String (v, 2);
            case Unit::tenth: return String (v, 1);
            case Unit::cluster: return clusterTime (v);
            case Unit::q: return "Q " + String (v, 2);
        }
        return String (v);
    }

    /** The first number in a typed text ("1,5 kHz" -> 1.5); false if there is none. */
    bool firstNumber (const String& text, float& out)
    {
        const auto t = text.replaceCharacter (',', '.');
        int i = 0;
        const int n = t.length();
        while (i < n && ! (CharacterFunctions::isDigit (t[i]) || ((t[i] == '-' || t[i] == '+' || t[i] == '.') && i + 1 < n
                                                                   && (CharacterFunctions::isDigit (t[i + 1]) || t[i + 1] == '.'))))
            ++i;
        if (i >= n)
            return false;
        int j = i + 1;
        while (j < n && (CharacterFunctions::isDigit (t[j]) || t[j] == '.'))
            ++j;
        out = t.substring (i, j).getFloatValue();
        return true;
    }

    /** Typed text to a plain value; units may be given ("12k", "300 ms" for seconds, "0.3 s" for milliseconds). */
    bool parse (Unit u, const String& text, float& out)
    {
        const auto t = text.trim().toLowerCase();
        if (u == Unit::decibelOff && (t.startsWith ("off") || t.contains ("inf")))
        {
            out = -60.0f;
            return true;
        }
        float v = 0;
        if (! firstNumber (t, v))
            return false;
        const bool ms = t.contains ("ms"), sec = ! ms && t.containsChar ('s') && ! t.startsWith ("q");
        switch (u)
        {
            case Unit::seconds: if (ms) v *= 0.001f; break;
            case Unit::millis: if (sec) v *= 1000.0f; break;
            case Unit::hertz: if (t.containsChar ('k')) v *= 1000.0f; break;
            case Unit::cluster: v = clusterFromMs (sec ? v * 1000.0f : v); break;
            default: break;
        }
        out = v;
        return true;
    }

    struct Def
    {
        String id, name;
        NormalisableRange<float> range;
        float def;
        Unit unit;
        String tip;
    };

    const char* const eqBandNames[5] = { "Low", "Low Mid", "Mid", "High Mid", "High" };

    std::vector<Def> makeDefs()
    {
        std::vector<Def> d {
            { pid::decay, "Decay", logRange (0.2f, 25.0f), 2.4f, Unit::seconds, "Reverb time at mid frequencies." },
            { pid::size, "Size", linRange (0, 100), 50, Unit::percent,
              "Room size: shapes the build up, the spacing of the early reflections and the diffusion." },
            { pid::predelay, "Pre-Delay", linRange (0, 340, 60), 12, Unit::millis, "Delay before the reverb starts." },
            { pid::mix, "Mix", linRange (0, 100), 35, Unit::percent, "Balance of dry signal and reverb. At 50 % both play at full level." },
            { pid::input, "Input", linRange (-24, 12), 0, Unit::decibel, "Input gain (dry signal and reverb)." },
            { pid::output, "Output", linRange (-24, 12), 0, Unit::decibel, "Output gain." },
            { pid::earlyLevel, "Early Level", linRange (-30, 12), 0, Unit::decibel, "Level of the early reflections." },
            { pid::earlyCut, "Early Cut", logRange (120, 22400), 12000, Unit::hertz,
              "High cut on the early reflections. Lower values sound darker." },
            { pid::earlyPos, "Early Position", linRange (-1, 8), 2, Unit::cluster, "Time at which the early reflections peak." },
            { pid::earlySpread, "Early Spread", logRange (20, 1000), 120, Unit::millis,
              "How long the early reflections take to fade after their peak." },
            { pid::earlyLead, "Early Lead", logRange (20, 2000), 150, Unit::millis,
              "How long the early reflections take to build up before their peak." },
            { pid::lateLevel, "Late Level", linRange (-30, 12), -8, Unit::decibel, "Level of the reverb tail." },
            { pid::lateCut, "Late Cut", logRange (200, 22400), 8000, Unit::hertz, "High cut on the reverb tail. Lower values sound darker." },
            { pid::lowMult, "Low Multiplier", logRange (0.2f, 3.5f), 1, Unit::multiplier,
              "Reverb time below the low crossover, as a multiple of Decay." },
            { pid::lowFreq, "Low Crossover", logRange (60, 6000), 400, Unit::hertz, "Below this frequency the low multiplier applies." },
            { pid::highMult, "High Multiplier", logRange (0.1f, 1.2f), 0.7f, Unit::multiplier,
              "Reverb time above the high crossover, as a multiple of Decay." },
            { pid::highFreq, "High Crossover", logRange (200, 16000), 4000, Unit::hertz, "Above this frequency the high multiplier applies." },
            { pid::diffusion, "Diffusion", linRange (0, 10), 5, Unit::tenth,
              "How strongly the reverb onset is smeared. Low values keep single echoes audible." },
            { pid::density, "Density", linRange (0, 10), 5, Unit::tenth, "Echo density of the tail. Low values sound grainier." },
            { pid::motion, "Motion", linRange (0, 10), 3, Unit::tenth, "Movement in the tail; softens metallic ringing." },
            { pid::bass, "Bass Bloom", linRange (-60, 0), -60, Unit::decibelOff,
              "A swelling bass layer under the early reverb. Off at the minimum." },
            { pid::echoLevel, "Echo Level", linRange (-60, -6), -60, Unit::decibelOff,
              "Level of a distant echo that follows the reverb onset. Off at the minimum." },
            { pid::echoTime, "Echo Time", linRange (20, 800, 250), 200, Unit::millis, "Delay of the echo." },
            { pid::echoMotion, "Echo Motion", linRange (0, 10), 0, Unit::tenth, "Drift of the echo's delay; blurs and detunes it slightly." },
        };
        const float eqHz[5] = { 100, 300, 1000, 3000, 8000 };
        for (int b = 0; b < 5; ++b)
        {
            const String n = String ("EQ ") + eqBandNames[b];
            const bool shelf = b == 0 || b == 4;
            d.push_back ({ pid::eqFreq[b], n + " Freq", logRange (20, 20000), eqHz[b], Unit::hertz,
                           shelf ? String ("Corner frequency of the ") + (b == 0 ? "low" : "high") + " shelf (reverb signal only)."
                                 : String ("Centre frequency of this band (reverb signal only).") });
            d.push_back ({ pid::eqGain[b], n + " Gain", linRange (-18, 18), 0, Unit::decibel,
                           shelf ? String ("Boost or cut ") + (b == 0 ? "below" : "above") + " the corner frequency."
                                 : String ("Boost or cut of this band.") });
            if (! shelf)
                d.push_back ({ pid::eqQ[b], n + " Q", logRange (0.2f, 10.0f), 0.7f, Unit::q, "Bandwidth: higher values make the band narrower." });
        }
        return d;
    }

    const std::vector<Def>& floatDefs()
    {
        static const std::vector<Def> d = makeDefs();
        return d;
    }

    const Def* findDef (const String& id)
    {
        for (auto& d : floatDefs())
            if (d.id == id)
                return &d;
        return nullptr;
    }
} // namespace

AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::character, 1 }, "Algorithm",
                                                        StringArray { "Classic", "Fluid" }, 0));
    for (auto& d : floatDefs())
    {
        const auto u = d.unit;
        const float fallback = d.def;
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { d.id, 1 }, d.name, d.range, d.def,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([u] (float v, int) { return format (u, v); })
                .withValueFromStringFunction ([u, fallback] (const String& t) {
                    float v = fallback;
                    parse (u, t, v);
                    return v;
                })));
    }
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid::bypass, 1 }, "Bypass", false));
    return layout;
}

const StringArray& soundParameterIds()
{
    static const StringArray ids { pid::character, pid::decay, pid::size, pid::predelay, pid::earlyLevel, pid::earlyCut,
                                   pid::earlyPos, pid::earlySpread, pid::earlyLead, pid::lateLevel, pid::lateCut, pid::lowMult, pid::lowFreq, pid::highMult,
                                   pid::highFreq, pid::diffusion, pid::density, pid::motion, pid::bass, pid::echoLevel,
                                   pid::echoTime, pid::echoMotion };
    static const StringArray withEq = [] {
        StringArray a (ids);
        for (int b = 0; b < 5; ++b)
        {
            a.add (pid::eqFreq[b]);
            a.add (pid::eqGain[b]);
            if (pid::eqQ[b].isNotEmpty())
                a.add (pid::eqQ[b]);
        }
        return a;
    }();
    return withEq;
}

float getPlain (const AudioProcessorValueTreeState& s, const String& id)
{
    if (auto* v = s.getRawParameterValue (id))
        return v->load();
    return 0.0f;
}

void setPlain (AudioProcessorValueTreeState& s, const String& id, float value)
{
    if (auto* p = s.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

miracle::Params engineParams (const AudioProcessorValueTreeState& s)
{
    auto v = [&s] (const String& id) { return getPlain (s, id); };
    miracle::Params p;
    p.character = (miracle::Character) jlimit (0, 1, roundToInt (v (pid::character)));
    p.decay = v (pid::decay);
    p.lowMult = v (pid::lowMult);
    p.lowFreq = v (pid::lowFreq);
    p.highMult = v (pid::highMult);
    p.highFreq = v (pid::highFreq);
    p.size = v (pid::size) / 100.0f;
    p.predelayMs = v (pid::predelay);
    p.diffusion = v (pid::diffusion) / 10.0f;
    p.density = v (pid::density) / 10.0f;
    p.motion = v (pid::motion) / 10.0f;
    p.lateCut = v (pid::lateCut);
    p.earlyCut = v (pid::earlyCut);
    p.earlyDb = v (pid::earlyLevel);
    p.lateDb = v (pid::lateLevel);
    const float bass = v (pid::bass), echo = v (pid::echoLevel);
    p.bassDb = bass <= -59.5f ? -100.0f : bass;
    p.echoDb = echo <= -59.5f ? -100.0f : echo;
    p.echoMs = v (pid::echoTime);
    p.echoMotion = v (pid::echoMotion) / 10.0f;
    p.earlyFocus = v (pid::earlyPos);
    p.earlySpread = v (pid::earlySpread);
    p.earlyLead = v (pid::earlyLead);
    p.seed = 1;
    return p;
}

bool parseTyped (const String& id, const String& text, float& value)
{
    if (auto* d = findDef (id))
    {
        if (! parse (d->unit, text, value))
            return false;
        value = d->range.getRange().clipValue (value);
        return true;
    }
    return false;
}

String parameterTooltip (const String& id)
{
    if (auto* d = findDef (id))
        return d->tip;
    return {};
}

int eqBandOf (const String& id)
{
    for (int b = 0; b < 5; ++b)
        if (id == pid::eqFreq[b] || id == pid::eqGain[b] || (pid::eqQ[b].isNotEmpty() && id == pid::eqQ[b]))
            return b;
    return -1;
}

String displayName (const String& id)
{
    if (const int b = eqBandOf (id); b >= 0)
        return String ("EQ ") + String (eqBandNames[b]).toUpperCase() + (b == 0 || b == 4 ? " SHELF" : "");
    if (id == pid::lowMult || id == pid::lowFreq) return "LOW SHELF";
    if (id == pid::highMult || id == pid::highFreq) return "HIGH SHELF";
    if (id == pid::character) return "ALGORITHM";
    for (auto& d : floatDefs())
        if (d.id == id)
            return d.name.toUpperCase();
    return id.toUpperCase();
}
} // namespace miracle
