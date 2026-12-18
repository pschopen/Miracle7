// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Global behaviour models of the two characters: how the controls shape reverb time over frequency, build up,
// level and colour. One set of constants per character, used for every setting.
#pragma once
#include <algorithm>
#include <cmath>

namespace miracle
{
struct CharacterModel
{
    // reverb time over frequency (see rawLogRatio): shelves half-way at aL * Low Freq and aH * High Freq with
    // slopes nL, nH, the low multiplier acting as Low Mult^kL; extra top loss (c0 + c1 S + (c2 + c4 S) ln(1/High
    // Mult) + c3 size) (f/10k)^q with S = T^2/(T^2 + xT^2) (grows with the decay and saturates); short decay terms
    double aL, nL, aH, nH, kL, c0, c1, xT, c2, c4, q, c3, sL, sH, tS;
    // build up: start level from decay (and diffusion / density), build up time from size and decay, shape
    // value = k0 + k1*size + k2*density + k3*diffusion + k4*ln(decay)
    double b0Db[5], lnTau[5], shape[5];
    double lean; // late field: lean of fresh energy to its own side
    double anchor; // reverb time at ~1.25 kHz relative to the decay setting
};

namespace model
{
inline const CharacterModel& get(int character)
{
    static const CharacterModel classic{
        0.35, 1.8, 5.0, 1.8, 0.8, -0.08, 0.25, 0.85, -0.8, 1.75, 1.1, 0.1, 2.2, -0.2, 0.14,
        { -25, 0, 0, -4, -1.25 }, { std::log(80.0), 0.5, 0, 0, 0.3 }, { 2.25, 0, 0, 0, 0 },
        0.55, 0.99
    };
    static const CharacterModel fluid{
        0.12, 0.7, 1.7, 3.3, 1.5, -0.5, 0.7, 0.5, -1.4, 2.0, 1.2, -0.13, 1.1, -0.45, 0.25,
        { -33, 0, 4, 0, -1.25 }, { std::log(80.0), 0.75, 0, 0, 0.2 }, { 3.7, 0, -1.5, 0, 0 },
        0.2, 1.01
    };
    return character == 1 ? fluid : classic;
}

// ln(T(f)/T) before normalisation. lowMult / highMult, lowFreq / highFreq: the controls (multipliers and
// crossovers), size 0..1.
inline double rawLogRatio(const CharacterModel& m, double f, double decay, double lowMult, double lowFreq,
                          double highMult, double highFreq, double size)
{
    const double SL = 1.0 / (1.0 + std::pow(f / (m.aL * lowFreq), m.nL));
    const double SH = 1.0 / (1.0 + std::pow(m.aH * highFreq / f, m.nH));
    const double top = std::pow(f / 1.0e4, m.q);
    const double S = decay * decay / (decay * decay + m.xT * m.xT);
    const double X = (m.c0 + m.c1 * S + (m.c2 + m.c4 * S) * std::log(1.0 / highMult) + m.c3 * size) * top;
    const double shortD = std::exp(-decay / m.tS);
    return m.kL * std::log(lowMult) * SL + std::log(highMult) * SH - X
           + shortD * (m.sL / (1.0 + (f / 200.0) * (f / 200.0)) + m.sH * top);
}

// T(f) / decay. The decay setting is the reverb time around 1.25 kHz (mean of the 1, 1.25 and 1.6 kHz third
// octaves) times a small offset per character; the shape comes from rawLogRatio.
inline double decayRatio(const CharacterModel& m, double f, double decay, double lowMult, double lowFreq,
                         double highMult, double highFreq, double size)
{
    static const double anchors[3] = { 1000.0, 1258.9, 1584.9 };
    double mean = 0;
    for (double fa : anchors) mean += std::exp(rawLogRatio(m, fa, decay, lowMult, lowFreq, highMult, highFreq, size));
    mean /= 3.0;
    return m.anchor * std::exp(rawLogRatio(m, f, decay, lowMult, lowFreq, highMult, highFreq, size)) / mean;
}

inline double lin(const double* k, double size, double density, double diffusion, double decay)
{
    return k[0] + k[1] * size + k[2] * density + k[3] * diffusion + k[4] * std::log(std::max(0.05, decay));
}

} // namespace model

// Early reflections: a fixed series of reflection clusters (alternating own side / opposite side) of a virtual
// space, each with the same shape; a pattern only chooses which cluster is the strongest (focus) and how fast the
// levels rise towards it (lead) and fall after it (spread): a two sided exponential in time (60 dB times in ms).
struct EarlyGenModel
{
    static constexpr int kClusters = 10;
    double pathM[kClusters];             // extra path length of each cluster (m); onset = path / speed of sound
    double rise, hold, decay, knee, decay2; // cluster shape: rise from -12 dB (ms), hold (ms), fall (dB/ms) to knee (dB), then slower
    double cross;                        // extra level of the opposite side clusters, dB
    double floor, floorSlope;            // diffuse part between the clusters: dB below the focus, dB/ms
    double lvl0, lvlFocus, lvlLead, lvlSpread; // focus level = lvl0 + lvlFocus*focus + lvlLead*ln(lead/100 ms) + lvlSpread*ln(spread/100 ms)
    // virtual room for the fine structure of every cluster: source and listener (heights, distance), each cluster a
    // wall reflection with its floor bounce, a facet of the wall and a diffracting edge (inverted), on the own side
    // and the opposite side walls; this share of the cluster energy comes as these fixed reflections
    double directM, sourceH, listenerH, facetM[2], edgeM[2], floorGain, facetGain, edgeGain, fixedShare;
};

namespace model
{
inline double clusterMs(const EarlyGenModel& m, int n) { return 1000.0 * m.pathM[n] / 343.0; }

inline const EarlyGenModel& earlyGen()
{
    static const EarlyGenModel m{ { 1.0, 4.6, 8.1, 13.8, 18.4, 23.1, 29.6, 36.3, 41.6, 46.3 },
        3.25, 4.25, 2.0, 21.0, 0.55, -1.0, -28.0, 0.175, -16.5, 0.35, -0.55, 0.6,
        6.0, 1.2, 1.5, { 0.25, 0.35 }, { 0.6, 0.8 }, 0.7, 0.5, -0.4, 0.5 };
    return m;
}
} // namespace model
} // namespace miracle
