// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
// The complete reverb (wet signal only): early field, late field, echo feed, levels.
#pragma once
#include "EarlyField.h"
#include "LateField.h"
#include <vector>

namespace miracle
{
enum class Character
{
    Classic = 0, // static late field, subtle random modulation
    Fluid = 1    // late field whose fine structure keeps moving
};

// All values in Miracle7's own units.
struct Params
{
    Character character = Character::Classic;
    float decay = 2.0f;                         // s, mid frequencies
    float lowMult = 1.0f, lowFreq = 400.0f;      // low decay multiplier, crossover (Hz)
    float highMult = 0.7f, highFreq = 4000.0f;   // high decay multiplier, crossover (Hz)
    float size = 0.5f;                           // 0..1
    float predelayMs = 0.0f;
    float diffusion = 0.5f;                      // 0..1
    float density = 0.5f;                        // 0..1
    float motion = 0.3f;                         // 0..1
    float lateCut = 8000.0f;                     // Hz
    float earlyCut = 12000.0f;                   // Hz
    float earlyDb = 0.0f, lateDb = 0.0f;         // levels of the two fields
    float bassDb = -100.0f;                      // bass bloom (<= -60: off)
    float echoDb = -100.0f, echoMs = 200.0f, echoMotion = 0.0f;
    float earlyFocus = 2.0f, earlyLead = 150.0f, earlySpread = 120.0f; // reflection pattern: focus cluster, rise / fall ms
    unsigned seed = 1;
};

// Realisation constants: how the networks are set up to follow the models in Model.h; index 0 = Classic,
// 1 = Fluid.
struct Tuning
{
    double lineOffsetMs[2] = { 20, 20 }, lineApRatio[2] = { 0.16, 0.16 }; // late lines: the output loop length (decay law below) + 0 .. lineOffsetMs
    double bloomTau[2] = { 0.8, 0.8 }, bloomShape[2] = { 0.9, 1 }, bloomStart[2] = { 8, 5 };
    double lean[2] = { 0.7, 0.25 };
    double hfAmt[2] = { 0.5, 0.3 }, hfHz[2] = { 3600, 2700 }, hfMs[2] = { 110, 140 };
    double lateDb[2] = { -13, -13.5 }, earlyDb[2] = { 11.5, 10.5 };
    // late colour: two low pass stages at r*cut (q <= 0: first order, r <= 0: off), tilt (dB/oct) and a low shelf
    double cutR1[2] = { 0.53, 1.03 }, cutQ1[2] = { 0.75, 0.5 }, cutR2[2] = { 1.6, 0 }, cutQ2[2] = { 0.9, 0.5 };
    double tiltDb[2] = { -0.5, 0.1 }, lowDb[2] = { -0.5, 1 }, airDb[2] = { -1, -1.5 }; // shelves at 100 Hz / 13 kHz
    // the late low shelf follows the decay: lowDb - lowPerDoubling * log2(decay / lowRefS), within +-lowMaxDb
    // (the network's late bass builds up with every pass, so long decays would grow boomy and short ones thin)
    double lowPerDoubling[2] = { 2, 0.5 }, lowRefS = 1.5, lowMaxDb = 6;
    double inBalDb[2] = { 2, 0 }, outBalDb[2] = { -1, -0.5 }; // late field: left/right skew of the cross feed
    double crossHpHz[2] = { 80, 80 };       // early field: the cross paths carry little bass
    // early colour
    double eCutR1[2] = { 1.9, 2 }, eCutQ1[2] = { 0.4, 0.4 }, eCutR2[2] = { 8.5, 8.5 }, eCutQ2[2] = { 2, 2 };
    double eTiltDb[2] = { 0.5, 0.5 }, eLowDb[2] = { 0, 0 }, ePeakDb[2] = { 6, 5 }; // early: low shelf at 300 Hz, broad peak at 290 Hz
    double xTauMs[2] = { 100, 17 };          // time constant of the energy exchange between the two line groups
    double sideMs[2] = { 80, 1000 };      // taps after this feed both sides alike
    // late level law (both characters): the late energy grows as decay + lateFirstS (the first pass is there at any
    // decay) and stops growing past lateLongS; the law makes up lateDampDb per halving of the high decay and
    // lateMakeup of the energy the build up holds back
    double lateFirstS = 0.1, lateLongS = 8.0, lateDampDb = 2.0, lateMakeup = 0.5;
    // Bass (the very low band): the bass bloom of the early field at bassDb0 + bassSlope * bassDb, a high pass on the
    // reflections themselves, and on the late field a low shelf of 10 log10(vlf0 + vlf1 10^(bassDb / 10)) dB
    double bassDb0 = 21, bassSlope = 1.3, bassHz = 70, bassHpHz = 15, bassStartMs = 1, bassDecayS = 0.8, bassDecayMinS = 0.25, bassDecayPerS = 0.5, bassApG = 0.5, bassCrossDb = -11, bassModMs = 3.0;
    double eBaseHpHz[2] = { 15, 15 };
    double vlfHz[2] = { 80, 80 }, vlf0[2] = { 1.3, 1.2 }, vlf1[2] = { 4.5, 5.5 };
    double rotateHz0 = 0.08, rotateHzMotion = 0.5, staticMs = 26, rotateBias = 0.6;
    // output loop length = outLoopMs0 + outLoopPerS * min(decay, outLoopCapS) (ms), right side outLoopSkewMs longer
    double outLoopMs0 = 14.5, outLoopPerS = 12.0, outLoopCapS = 3.0, outLoopSkewMs = 1.25, outLoopFb = 0.5;
    double outLoopGain[2] = { 1.5, 1.5 };
    static Tuning& global()
    {
        static Tuning t;
        return t;
    }
};

// Colour filter: low pass stages relative to a cut frequency, a tilt and a low shelf.
// The chain is normalised to 0 dB in the mid band (400 Hz - 1 kHz), boost limited to +6 dB.
void designColour(BiquadChain<6>& ch, double cut, double r1, double q1, double r2, double q2, double tiltDbPerOct,
                  double lowDb, double lowHz, double airDb, double sr, double peakDb = 0.0);

class Engine
{
public:
    void prepare(double sampleRate, int maxBlock);
    void reset();
    void setParams(const Params& p);
    const Params& params() const { return par; }
    // wet stereo output (written, not added). Parts: bit 0 = early, bit 1 = late (for tests).
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, int parts = 3) noexcept;

    // the reverb time over frequency that the current parameters ask for
    static double decayAt(const Params& p, double f);
    double realisedDecay(double f) const { return late.realisedDecay(f); }
    int earlyTapCount() const { return early.tapCount(); }
    LateDesign lateDesign(const Params& p) const;
    EarlyDesign earlyDesign(const Params& p) const;

private:
    double sr = 48000;
    int maxBlock = 512;
    Params par;
    EarlyField early;
    LateField late;
    float curFocus = -100, curLead = -100, curSpread = -100;
    BiquadChain<6> lateCut[2], earlyCol[2];
    float inBal[2] = { 1, 1 }, outBal[2] = { 1, 1 };
    DelayLine echo[2];
    std::array<Allpass, 3> echoAp[2];   // the echo returns from a distant, scattering surface
    float echoGain = 0, echoPhase = 0;
    float earlyGain = 1, lateGain = 1;          // targets
    float earlyGainNow = 1, lateGainNow = 1, gainCoef = 0.001f; // ramped per sample (10 ms)
    bool running = false;                       // audio since prepare / reset (else gains jump to their targets)
    Biquad dcBlock[2], vlfShelf[2];
    std::vector<float> bufEL, bufER, bufLL, bufLR, bufIL, bufIR;
};

} // namespace miracle
