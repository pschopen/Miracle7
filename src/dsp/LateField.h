// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Late field: 16 line feedback delay network.
//  - input: pre-delay, all pass diffusion, then a tapped "bloom" injection that shapes the build up
//  - loop: modulated delay (band limited read), all pass, octave graphic EQ as frequency dependent loss,
//    orthogonal mixing (fast Walsh-Hadamard + permutation)
//  - "Fluid" character: several independent injection tap sets whose signed weights rotate slowly, so every
//    note excites a different fine structure while the envelope and spectrum stay the same
#pragma once
#include "DelayLine.h"
#include "Filters.h"
#include <array>
#include <vector>

namespace miracle
{
struct LateDesign
{
    double sampleRate = 48000;
    // reverb time (s) at the GraphicEq grid frequencies (GraphicEq::kGrid points)
    std::array<double, GraphicEq::kGrid> decayAt{};
    double lineMs = 25;          // shortest line (ms); follows the decay, not the size
    double lineSpread = 20;      // the other lines are up to this much longer (ms), at irregular steps
    double allpassRatio = 0.18;  // in-line all pass length relative to the line
    double allpassGain = 0.5;
    double diffusion = 0.5;      // input diffusers 0..1
    double diffusionMs = 6;      // longest input diffuser
    double predelayMs = 0;
    // bloom: energy relative to the decay line rises as b0 + (1-b0)(1-exp(-(t/tau)^p)) over the injection taps
    double bloomTauMs = 60, bloomShape = 1.6, bloomStartDb = -28, bloomLengthMs = 300;
    double staticMs = 40;        // injection before this time is the same in every tap set
    int tapSets = 1;             // 1 = static ("Classic"), up to 4 = rotating ("Fluid")
    double rotateHz = 0.25;      // speed of the tap set rotation
    double rotateBias = 0.0;     // fixed share of tap set 0 (a common component of every note)
    double lean = 0.5;           // 0..1: how much fresh energy stays on its own side
    // slower build up of the highs: early taps take hfAmt*exp(-t/hfMs) of a low passed (hfHz) input
    double hfAmt = 0.0, hfHz = 3000, hfMs = 150;
    // energy exchange between the left (even) and right (odd) line groups: time constant (ms)
    double crossTauMs = 40;
    double sideMs = 1000;        // taps after this time feed both line groups alike
    double modDepthMs = 0.1, modRateHz = 0.5, modRandom = 1.0; // line delay modulation
    // output loop: what the lines lose per pass (input minus output of the loss filter) is gathered per output
    // side and passes a short feedback loop before it is heard; its length follows the decay, so short decays
    // get a stronger, shorter flutter and long ones hardly any (the lost energy per pass sets its weight)
    double outLoopMs = 0;        // loop length of the left output (0 = off)
    double outLoopSkewMs = 1.25; // the right output's loop is this much longer
    double outLoopFb = 0.5;      // feedback of the loop = outLoopFb * its own gain per pass at the reverb's decay
    double outLoopGain = 0;      // level of the loop output
    unsigned seed = 1;
};

class LateField
{
public:
    static constexpr int N = 16;
    static constexpr int kTapsPerChannel = 64;
    static constexpr int kMaxSets = 4;

    void prepare(double sampleRate, int maxBlock);
    void reset();
    // Applies a new design. Light changes (decay, gains) are glitch free; line lengths glide.
    void setDesign(const LateDesign& d);
    // in: dry stereo; out: late field written (not added)
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;
    void processBlock(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;
    // the decay a line of the current design actually realises at frequency f (for tests)
    double realisedDecay(double f) const;

private:
    void designLoss();
    void designTaps();
    void designLines();

    LateDesign des;
    double sr = 48000;
    GraphicEq geq;

    struct Line
    {
        DelayLine delay;
        Allpass ap;
        BiquadChain<GraphicEq::kBands> loss;
        float len = 1000, lenTarget = 1000;   // samples
        float modPhase = 0, modInc = 0;
        float rndA = 0, rndB = 0, rndPos = 0, rndInc = 0;
        Rng rng{1};
    };
    std::array<Line, N> lines;
    float lenGlide = 0.999f;

    DelayLine pre[2];
    std::array<Allpass, 6> diff[2];
    // input history for the block wise injection: histLen samples followed by the current block
    std::vector<float> histFull[2], histLp[2];
    std::vector<float> injBuf;       // (kMaxSets + 1) x N x maxBlock: static part, then one per tap set
    int histLen = 0;
    float lpState[2] = { 0, 0 }, lpCoef = 0;

    struct Tap
    {
        int delay = 0;
        int line = 0, partner = 0;
        float pSign = 1;
        int set = 0;          // -1 = static (all sets)
        float gain = 0, target = 0;
        float dark = 0;       // share of the low passed input
    };
    std::vector<Tap> taps[2];

    // rotating set weights (orthonormal rotation in kMaxSets dimensions)
    std::array<float, kMaxSets> setW{1, 0, 0, 0};
    std::array<float, kMaxSets> rotAngle{};
    std::array<float, kMaxSets> rotSpeed{};
    Rng rotRng{7};

    std::array<float, N> outWL{}, outWR{};
    DelayLine outLoop[2];
    float outLoopLen[2] = { 0, 0 }, outLoopG = 0, outLoopFbF = 0, outNorm = 1;

    float xc = 0.7071f, xs = 0.7071f; // group coupling rotation
    std::vector<float> scratchL, scratchR;
    int maxBlock = 512;
    bool designed = false;
};

} // namespace miracle
