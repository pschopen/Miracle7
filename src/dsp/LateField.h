// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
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
    // Applies a new design while playing: new line, all pass and loop lengths are reached by short crossfades of
    // the old and new read (no pitch glide), moved injection taps fade out and in, gains ramp.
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
        float lenTarget = 1000;               // samples (the design)
        float len = 1000, lenFrom = 1000;     // read length now, the one being faded out
        float fade = 1;                       // crossfade position (1 = done)
        float modPhase = 0, modInc = 0;
        float rndA = 0, rndB = 0, rndPos = 0, rndInc = 0;
        Rng rng{1};
    };
    std::array<Line, N> lines;
    // the loss filters of all lines side by side (band major, line minor): one band of all 16 lines is computed
    // together (vectorised); coefficients are copied from Line::loss after each design
    struct LossBank
    {
        alignas(16) double b0[GraphicEq::kBands][N], b1[GraphicEq::kBands][N], b2[GraphicEq::kBands][N];
        alignas(16) double a1[GraphicEq::kBands][N], a2[GraphicEq::kBands][N];
        alignas(16) double z1[GraphicEq::kBands][N], z2[GraphicEq::kBands][N];
        int used = 0;
    } bank;
    float fadeInc = 0.001f;          // 1 / crossfade length (samples)
    // while a control moves, line and loop lengths and the injection tap times stay (the loss and the tap gains
    // follow at once); the new lengths and times come once the design has rested for restLen samples
    bool held = false, applyingHeld = false;
    bool running = false;            // audio has passed since prepare / reset (else new designs apply at once)
    double heldLineMs = 0, heldOutLoopMs = 0, heldBloomLengthMs = 0;
    int restSamples = 0, restLen = 7200;

    DelayLine pre[2];
    std::array<Allpass, 6> diff[2];
    // input history for the block wise injection: histLen samples followed by the current block
    std::vector<float> histFull[2], histLp[2];
    std::vector<float> injBuf;       // (kMaxSets + 1) x N x maxBlock: static part, then one per tap set
    int histLen = 0;
    size_t histOff = 0;          // start of the current window (the buffer slides, compacted when full)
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
    std::vector<Tap> fading[2];     // taps of an earlier design that are fading out

    // rotating set weights (orthonormal rotation in kMaxSets dimensions)
    std::array<float, kMaxSets> setW{1, 0, 0, 0};
    std::array<float, kMaxSets> rotAngle{};
    std::array<float, kMaxSets> rotSpeed{};
    Rng rotRng{7};

    std::array<float, N> outWL{}, outWR{};
    DelayLine outLoop[2];
    float outLoopLen[2] = { 0, 0 }, outLoopG = 0, outLoopFbF = 0, outNorm = 1;
    float outLoopCur[2] = { 0, 0 }, outLoopFrom[2] = { 0, 0 }, outLoopFade[2] = { 1, 1 };

    float xc = 0.7071f, xs = 0.7071f; // group coupling rotation
    std::vector<float> scratchL, scratchR;
    int maxBlock = 512;
    bool designed = false;
};

} // namespace miracle
