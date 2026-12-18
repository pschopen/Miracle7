// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
// Early field: sparse random pulses (velvet noise) shaped by a reflection pattern, true stereo, followed by
// very short diffusers and the early cut; plus the "bass bloom": a small low frequency reverb of its own.
#pragma once
#include "DelayLine.h"
#include "Filters.h"
#include <array>
#include <vector>

namespace miracle
{
// One stretch of a reflection pattern: energy envelope linear in dB from (t0, db0) to (t1, db1), ms / dB.
struct EarlySegment
{
    float t0, t1, db0, db1;
    float density = 1.0f; // share of the full pulse density
    int cluster = -1;     // reflection cluster it belongs to (-1: diffuse part)
};

// A reflection pattern: segments for the four paths L->L, L->R, R->L, R->R.
struct EarlyPattern
{
    std::array<std::vector<EarlySegment>, 4> path;
    double levelDb = -17.0; // level of the strongest cluster (the bass bloom follows it)
};

// Builds a reflection pattern from the early generator model (Model.h): focus 0..9 (cluster index),
// lead and spread (width of the level fall before / after the focus, in clusters).
EarlyPattern makeEarlyPattern(double focus, double lead, double spread);

struct EarlyDesign
{
    double pulsesPerSecond = 2500;
    double crossHpHz = 0;          // high pass on the cross paths (L->R, R->L), 0 = off
    double cutHz = 12000;          // early cut (low pass)
    double cutQ = 0.707;
    double baseHpHz = 0;           // high pass on the reflections (not the bass bloom), 0 = off
    double bassDb = -100;          // bass bloom level (dB, <= -60 = off)
    double bassHz = 100;           // bass bloom low pass (4th order)
    double bassHpHz = 20;          // bass bloom high pass (2nd order)
    double bassStartMs = 40, bassDecayS = 0.8, bassCrossDb = -11;
    double bassApMs[3] = { 17.3, 29.1, 43.7 }, bassApG = 0.62; // feed: all passes smear the onset, flat spectrum
    // slow variation of the later reflections: varying share = var0 + var1 * ramp(varStartMs .. +varRampMs) on the own
    // side paths, var0 + var1x * ramp on the opposite side (those stay nearly fixed)
    double var0 = 0.04, var1 = 0.15, var1x = 0.0, varStartMs = 70, varRampMs = 50, varHz = 0.3;
    // the bass bloom's all passes and lines are slowly modulated by up to this much (ms): its onset stays, its
    // continuation differs a little from note to note
    double bassModMs = 3.0;
    unsigned seed = 1;
};

class EarlyField
{
public:
    void prepare(double sampleRate, int maxBlock = 512);
    void reset();
    void setPattern(const EarlyPattern& p);
    void setDesign(const EarlyDesign& d);
    int tapCount() const { return int(taps[0].size() + taps[1].size() + taps[2].size() + taps[3].size()); }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;

private:
    void buildTaps();
    void processBlock(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;
    double sr = 48000;
    EarlyPattern pattern;
    EarlyDesign des;
    struct Tap
    {
        int delay;
        float gain;
        float a = 1, b = 0, c = 0; // gain factor a + b cos(phi_k) + c sin(phi_k)
        int k = 0;
    };
    double lfoPhase = 0, lfoInc = 0; // unwrapped (several multiples of it are used)
    float bassMod[2][8] = {}, bassApMod[2][3] = {};
    float lfoC[8] = {}, lfoS[8] = {};
    // taps per path (LL, LR, RL, RR); for the block loop the delays and current gains are kept apart
    std::vector<Tap> taps[4];
    std::vector<int> tapDelay[4];
    std::vector<float> tapEff[4];
    std::vector<float> hist[2];      // input history (histLen samples) followed by the current block
    std::vector<float> pathBuf[4];
    int histLen = 0, blockMax = 512;
    size_t histOff = 0;              // start of the current window (the buffer slides, compacted when full)
    std::array<Allpass, 2> fill[2];
    BiquadChain<2> cut[2];
    Biquad crossHp[2];
    BiquadChain<1> baseHp[2];
    // bass bloom: per input side, band pass, a delay and three all passes into an 8 line network
    struct Bass
    {
        BiquadChain<3> lp;
        DelayLine feed;
        int feedD = 1;
        std::array<Allpass, 3> ap;
        std::array<DelayLine, 8> line;
        std::array<int, 8> len{};
        float g = 0.9f;
    } bass[2];
    float bassOwn = 0, bassCross = 0, bassModS = 0;
    void updateBassGain();
    bool bassOn = false;
};

} // namespace miracle
