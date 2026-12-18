// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Engine.h"
#include "Model.h"
#include <algorithm>
#include <cmath>

namespace miracle
{
namespace
{
inline double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
} // namespace

void designColour(BiquadChain<6>& ch, double cut, double r1, double q1, double r2, double q2, double tilt,
                  double lowDb, double lowHz, double airDb, double sr, double peakDb)
{
    ch.used = 0;
    auto stage = [&](double r, double q) {
        if (r <= 0 || r * cut >= 0.45 * sr) return;
        if (q <= 0) ch.s[(size_t) ch.used++].lowpass1(r * cut, sr);
        else ch.s[(size_t) ch.used++].lowpass(r * cut, q, sr);
    };
    stage(r1, q1);
    stage(r2, q2);
    // tilt: a broad shelf centred at 1 kHz spanning about 5 octaves
    if (tilt != 0) ch.s[(size_t) ch.used++].highShelf(1000.0, tilt * 5.0, sr, 0.3);
    if (lowDb != 0) ch.s[(size_t) ch.used++].lowShelf(lowHz, lowDb, sr, 1.0);
    if (peakDb != 0) ch.s[(size_t) ch.used++].peaking(290.0, 1.2, peakDb, sr);
    if (airDb != 0 && 13000.0 < 0.45 * sr) ch.s[(size_t) ch.used++].highShelf(13000.0, airDb, sr, 1.0);
    if (ch.used == 0) return;
    double pw = 0;
    for (double f : { 400.0, 500.0, 630.0, 800.0, 1000.0 }) pw += std::pow(ch.magnitude(f, sr), 2.0);
    const double g = std::min(2.0, 1.0 / std::sqrt(pw / 5.0));
    ch.s[0].b0 *= g; ch.s[0].b1 *= g; ch.s[0].b2 *= g;
}

double Engine::decayAt(const Params& p, double f)
{
    const auto& m = model::get(p.character == Character::Fluid ? 1 : 0);
    const double r = model::decayRatio(m, f, p.decay, std::clamp(p.lowMult, 0.1f, 10.0f), std::clamp(p.lowFreq, 20.0f, 5000.0f),
                                       std::clamp(p.highMult, 0.05f, 1.5f), std::clamp(p.highFreq, 100.0f, 20000.0f),
                                       std::clamp(p.size, 0.0f, 1.0f));
    return std::clamp(p.decay * r, 0.05, 60.0);
}

LateDesign Engine::lateDesign(const Params& p) const
{
    const Tuning& tu = Tuning::global();
    const int c = p.character == Character::Fluid ? 1 : 0;
    const auto& m = model::get(c);
    LateDesign d;
    for (int g = 0; g < GraphicEq::kGrid; ++g)
        d.decayAt[(size_t) g] = decayAt(p, GraphicEq::gridFreq(g));
    const double s = std::clamp(double(p.size), 0.0, 1.0);
    // loop lengths follow the decay (longer decays get longer, denser loops), up to outLoopCapS; Size acts on the
    // build up, diffusion and the early field
    const double loopMs = tu.outLoopMs0 + tu.outLoopPerS * std::min(double(p.decay), tu.outLoopCapS);
    d.lineMs = loopMs;
    d.lineSpread = tu.lineOffsetMs[c];
    d.allpassRatio = tu.lineApRatio[c];
    d.allpassGain = 0.35 + 0.35 * p.density;
    d.diffusion = p.diffusion;
    d.diffusionMs = 4.0 + 8.0 * s;
    d.predelayMs = p.predelayMs;
    d.bloomStartDb = model::lin(m.b0Db, s, p.density, p.diffusion, p.decay) + tu.bloomStart[c];
    // the build up slows with the decay like the loops grow: up to outLoopCapS, then it stays
    d.bloomTauMs = std::exp(model::lin(m.lnTau, s, p.density, p.diffusion, std::min(double(p.decay), tu.outLoopCapS))) * tu.bloomTau[c];
    d.bloomShape = std::clamp(model::lin(m.shape, s, p.density, p.diffusion, p.decay) * tu.bloomShape[c], 0.5, 6.0);
    d.bloomLengthMs = std::clamp(3.5 * d.bloomTauMs, 100.0, 750.0);
    d.staticMs = tu.staticMs;
    d.tapSets = c == 1 ? 4 : 1;
    d.rotateHz = tu.rotateHz0 + tu.rotateHzMotion * p.motion;
    d.rotateBias = tu.rotateBias;
    d.lean = tu.lean[c];
    d.hfAmt = tu.hfAmt[c];
    d.hfHz = tu.hfHz[c];
    d.hfMs = tu.hfMs[c];
    d.crossTauMs = tu.xTauMs[c];
    d.outLoopMs = loopMs;
    d.outLoopSkewMs = tu.outLoopSkewMs;
    d.outLoopFb = tu.outLoopFb;
    d.outLoopGain = tu.outLoopGain[c];
    d.sideMs = tu.sideMs[c];
    if (c == 1)
    {
        // shallow loop modulation: the movement comes from the rotating injection
        d.modDepthMs = 0.04 + 0.45 * p.motion;
        d.modRateHz = 0.15 + 0.6 * p.motion;
        d.modRandom = p.motion < 0.3f ? 0.0 : 1.0;
    }
    else
    {
        d.modDepthMs = 0.35 * p.motion; // Classic: a nearly static late field
        d.modRateHz = 0.3 + 0.9 * p.motion;
        d.modRandom = 1.0;
    }
    d.seed = p.seed;
    return d;
}

EarlyDesign Engine::earlyDesign(const Params& p) const
{
    const Tuning& tu = Tuning::global();
    EarlyDesign d;
    d.cutHz = 0; // the engine applies the early colour
    d.bassDb = p.bassDb > -60 ? tu.bassDb0 + tu.bassSlope * p.bassDb : -100.0;
    d.bassHz = tu.bassHz;
    d.bassHpHz = tu.bassHpHz;
    d.bassStartMs = tu.bassStartMs;
    // the bass bloom follows the decay (half of it) between bassDecayMinS and bassDecayS
    d.bassDecayS = std::clamp(tu.bassDecayPerS * double(p.decay), tu.bassDecayMinS, tu.bassDecayS);
    d.bassApG = tu.bassApG;
    d.bassCrossDb = tu.bassCrossDb;
    d.bassModMs = tu.bassModMs;
    d.baseHpHz = tu.eBaseHpHz[p.character == Character::Fluid ? 1 : 0];
    d.crossHpHz = tu.crossHpHz[p.character == Character::Fluid ? 1 : 0];
    d.seed = p.seed;
    return d;
}

void Engine::prepare(double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    maxBlock = maxBlockSize;
    early.prepare(sr, maxBlock);
    late.prepare(sr, maxBlock);
    for (auto& e : echo) e.prepare(int(1.1 * sr));
    {
        const double apMs[3] = { 2.3, 3.7, 5.9 };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 3; ++k)
            {
                echoAp[c][(size_t) k].prepare(int(0.05 * sr));
                echoAp[c][(size_t) k].len = std::max(1, int((apMs[k] + 1.3 * c) * sr / 1000.0));
                echoAp[c][(size_t) k].g = 0.5f;
            }
    }
    for (auto* b : { &bufEL, &bufER, &bufLL, &bufLR, &bufIL, &bufIR }) b->assign((size_t) maxBlock, 0.0f);
    curFocus = -100;
    gainCoef = float(1.0 - std::exp(-1.0 / (0.01 * sr)));
    setParams(par);
    reset();
}

void Engine::reset()
{
    early.reset();
    late.reset();
    for (auto& c : lateCut) c.reset();
    for (auto& c : earlyCol) c.reset();
    for (auto& b : dcBlock) b.reset();
    for (auto& b : vlfShelf) b.reset();
    for (auto& e : echo) e.reset();
    for (auto& c : echoAp) for (auto& a : c) a.reset();
    earlyGainNow = earlyGain;
    lateGainNow = lateGain;
    running = false;
}

// share of the late energy that is there with the build up, relative to an instant start (dB, <= 0): the
// injection taps keep the decay line, so a slow build up only removes energy from its first part
static double buildUpEnergyDb(const LateDesign& d)
{
    const double tmid = std::max(0.05, 0.5 * (d.decayAt[12] + d.decayAt[15]));
    const double g = 2.0 * 6.9078 / tmid, b0 = std::pow(10.0, d.bloomStartDb / 10.0), tau = std::max(1.0, d.bloomTauMs);
    const int n = int(std::min(d.bloomLengthMs, 2000.0));
    double lost = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = (i + 0.5) / 1000.0;
        lost += (1.0 - b0) * std::exp(-std::pow(t * 1000.0 / tau, d.bloomShape)) * std::exp(-g * t) * g / 1000.0;
    }
    return 10.0 * std::log10(std::max(0.05, 1.0 - lost));
}

void Engine::setParams(const Params& p)
{
    par = p;
    const LateDesign ld = lateDesign(p);
    late.setDesign(ld);
    early.setDesign(earlyDesign(p));
    if (p.earlyFocus != curFocus || p.earlyLead != curLead || p.earlySpread != curSpread)
    {
        early.setPattern(makeEarlyPattern(p.earlyFocus, p.earlyLead, p.earlySpread));
        curFocus = p.earlyFocus; curLead = p.earlyLead; curSpread = p.earlySpread;
    }
    const Tuning& tu = Tuning::global();
    const int c = p.character == Character::Fluid ? 1 : 0;
    const double lateLowDb = tu.lowDb[c] - std::clamp(tu.lowPerDoubling[c] * std::log2(std::clamp(double(p.decay), 0.05, 60.0) / tu.lowRefS),
                                                      -tu.lowMaxDb, tu.lowMaxDb);
    for (int k = 0; k < 2; ++k)
    {
        designColour(lateCut[k], p.lateCut, tu.cutR1[c], tu.cutQ1[c], tu.cutR2[c], tu.cutQ2[c], tu.tiltDb[c], lateLowDb, 100.0, tu.airDb[c], sr);
        designColour(earlyCol[k], p.earlyCut, tu.eCutR1[c], tu.eCutQ1[c], tu.eCutR2[c], tu.eCutQ2[c], tu.eTiltDb[c], tu.eLowDb[c], 300.0, 0.0, sr, tu.ePeakDb[c]);
    }
    for (auto& b : dcBlock) b.highpass1(12.0, sr);
    {
        const double layer = p.bassDb > -60 ? std::pow(10.0, p.bassDb / 10.0) : 0.0;
        const double vlfDb = 10.0 * std::log10(std::max(1e-3, tu.vlf0[c] + tu.vlf1[c] * layer));
        for (auto& b : vlfShelf) b.lowShelf(tu.vlfHz[c], vlfDb, sr, 1.0);
    }
    for (int k = 0; k < 2; ++k)
    {
        inBal[k] = float(dbToLin((k ? -0.5 : 0.5) * tu.inBalDb[c]));
        outBal[k] = float(dbToLin((k ? -0.5 : 0.5) * tu.outBalDb[c]));
    }
    earlyGain = float(dbToLin(p.earlyDb + tu.earlyDb[c]));
    {
        // late level: decay law (see Tuning), a make up for high damping and for part of the energy the
        // build up holds back (the decay line itself always starts at the same level)
        const double T = std::clamp(double(p.decay), 0.05, 60.0);
        const double windowDb = 10.0 * std::log10(1.0 + tu.lateFirstS / T) - 10.0 * std::log10(1.0 + std::pow(T / tu.lateLongS, 2.0));
        const double dampDb = -tu.lateDampDb * std::log2(std::clamp(double(p.highMult), 0.05, 1.5));
        const double makeupDb = -tu.lateMakeup * buildUpEnergyDb(ld);
        lateGain = float(dbToLin(p.lateDb + tu.lateDb[c] + windowDb + dampDb + makeupDb));
    }
    echoGain = p.echoDb > -60 ? float(dbToLin(p.echoDb)) : 0.0f;
    if (!running) { earlyGainNow = earlyGain; lateGainNow = lateGain; }
}

void Engine::process(const float* inL, const float* inR, float* outL, float* outR, int n, int parts) noexcept
{
    running = true;
    int done = 0;
    while (done < n)
    {
        const int m = std::min(maxBlock, n - done);
        const float* xl = inL + done;
        const float* xr = inR + done;
        // echo: a delayed copy of the input that feeds the late field
        const float* lateInL = xl;
        const float* lateInR = xr;
        if (echoGain > 0)
        {
            const float base = float(par.echoMs * sr / 1000.0);
            const float depth = float(par.echoMotion * 0.002 * sr);
            const float inc = float(2 * kPi * 0.7 / sr);
            for (int i = 0; i < m; ++i)
            {
                echoPhase += inc;
                if (echoPhase > 2 * float(kPi)) echoPhase -= 2 * float(kPi);
                echo[0].push(xl[i]);
                echo[1].push(xr[i]);
                const float d = std::max(8.0f, base + depth * std::sin(echoPhase));
                float el = echo[0].readLinear(d), er = echo[1].readLinear(d);
                for (auto& a : echoAp[0]) el = a.process(el);
                for (auto& a : echoAp[1]) er = a.process(er);
                bufIL[(size_t) i] = xl[i] + echoGain * el;
                bufIR[(size_t) i] = xr[i] + echoGain * er;
            }
            lateInL = bufIL.data();
            lateInR = bufIR.data();
        }
        if (parts & 2)
        {
            for (int i = 0; i < m; ++i)
            {
                bufIL[(size_t) i] = inBal[0] * lateInL[i];
                bufIR[(size_t) i] = inBal[1] * lateInR[i];
            }
            late.process(bufIL.data(), bufIR.data(), bufLL.data(), bufLR.data(), m);
            for (int i = 0; i < m; ++i)
            {
                lateGainNow += gainCoef * (lateGain - lateGainNow);
                bufLL[(size_t) i] = lateGainNow * outBal[0] * vlfShelf[0].process(lateCut[0].process(dcBlock[0].process(bufLL[(size_t) i])));
                bufLR[(size_t) i] = lateGainNow * outBal[1] * vlfShelf[1].process(lateCut[1].process(dcBlock[1].process(bufLR[(size_t) i])));
            }
        }
        else
            std::fill(bufLL.begin(), bufLL.begin() + m, 0.0f), std::fill(bufLR.begin(), bufLR.begin() + m, 0.0f);
        if (parts & 1)
            early.process(xl, xr, bufEL.data(), bufER.data(), m);
        else
            std::fill(bufEL.begin(), bufEL.begin() + m, 0.0f), std::fill(bufER.begin(), bufER.begin() + m, 0.0f);
        for (int i = 0; i < m; ++i)
        {
            earlyGainNow += gainCoef * (earlyGain - earlyGainNow);
            outL[done + i] = earlyGainNow * earlyCol[0].process(bufEL[(size_t) i]) + bufLL[(size_t) i];
            outR[done + i] = earlyGainNow * earlyCol[1].process(bufER[(size_t) i]) + bufLR[(size_t) i];
        }
        done += m;
    }
}

} // namespace miracle
