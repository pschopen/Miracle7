// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LateField.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace miracle
{
namespace
{
bool isPrime(int n)
{
    if (n < 2) return false;
    for (int d = 2; d * d <= n; ++d)
        if (n % d == 0) return false;
    return true;
}
int nearestPrime(int n, const std::vector<int>& taken)
{
    for (int o = 0; o < 1000; ++o)
        for (int s : { n + o, n - o })
            if (s > 2 && isPrime(s) && std::find(taken.begin(), taken.end(), s) == taken.end()) return s;
    return n;
}
// order in which the line length ratios are dealt to the lines, so that neighbours (and the two input sides)
// get a mix of short and long lines
constexpr int kOrder[16] = { 0, 9, 5, 14, 2, 11, 7, 12, 4, 13, 1, 8, 6, 15, 3, 10 };
// sign patterns: two orthogonal rows of a 16 point Hadamard matrix (output L and R read the lines with them)
inline float hadamardSign(int row, int col)
{
    int x = row & col, b = 0;
    while (x) { b ^= (x & 1); x >>= 1; }
    return b ? -1.0f : 1.0f;
}
inline void fwht8(float* v) noexcept
{
    for (int h = 1; h < 8; h <<= 1)
        for (int i = 0; i < 8; i += h << 1)
            for (int j = i; j < i + h; ++j)
            {
                const float a = v[j], b = v[j + h];
                v[j] = a + b;
                v[j + h] = a - b;
            }
}
constexpr int kPerm8[8] = { 3, 6, 1, 4, 7, 2, 5, 0 };
constexpr int kPerm8b[8] = { 5, 2, 7, 4, 1, 6, 3, 0 };
} // namespace

void LateField::prepare(double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    maxBlock = maxBlockSize;
    geq.prepare(sr);
    const int maxLine = int(0.32 * sr);
    for (auto& l : lines)
    {
        l.delay.prepare(maxLine);
        l.ap.prepare(int(0.06 * sr));
    }
    for (int c = 0; c < 2; ++c)
    {
        pre[c].prepare(int(0.52 * sr));
        outLoop[c].prepare(int(0.08 * sr));
        for (auto& a : diff[c]) a.prepare(int(0.03 * sr));
        histLen = int(0.8 * sr) + 8;
        fading[c].reserve(4 * (size_t) kTapsPerChannel * kMaxSets);
        histFull[c].assign((size_t) (2 * histLen + maxBlock), 0.0f);
        histLp[c].assign((size_t) (2 * histLen + maxBlock), 0.0f);
    }
    // length changes: 20 ms crossfades, shorter than the 30 ms between parameter updates
    fadeInc = float(1.0 / (0.02 * sr));
    for (auto& l : lines) l.ap.fadeLen = int(0.02 * sr);
    for (auto& d : diff) for (auto& a : d) a.fadeLen = int(0.02 * sr);
    injBuf.assign((size_t) ((kMaxSets + 1) * N * maxBlock), 0.0f);
    restLen = int(0.15 * sr);
    if (held) { des.lineMs = heldLineMs; des.outLoopMs = heldOutLoopMs; des.bloomLengthMs = heldBloomLengthMs; held = false; }
    designed = false;
    setDesign(des);
    reset();
}

void LateField::reset()
{
    running = false;
    if (held)
    {
        LateDesign d = des;
        d.lineMs = heldLineMs;
        d.outLoopMs = heldOutLoopMs;
        d.bloomLengthMs = heldBloomLengthMs;
        held = false;
        setDesign(d);
    }
    for (auto& l : lines)
    {
        l.delay.reset();
        l.ap.reset();
        l.loss.reset();
        l.len = l.lenFrom = l.lenTarget;
        l.fade = 1;
    }
    std::memset(bank.z1, 0, sizeof(bank.z1));
    std::memset(bank.z2, 0, sizeof(bank.z2));
    for (int c = 0; c < 2; ++c)
    {
        pre[c].reset();
        outLoop[c].reset();
        outLoopCur[c] = outLoopFrom[c] = outLoopLen[c];
        outLoopFade[c] = 1;
        fading[c].clear();
        std::fill(histFull[c].begin(), histFull[c].end(), 0.0f);
        std::fill(histLp[c].begin(), histLp[c].end(), 0.0f);
        histOff = 0;
        lpState[c] = 0;
        for (auto& a : diff[c]) a.reset();
        for (auto& t : taps[c]) t.gain = t.target;
    }
}

void LateField::setDesign(const LateDesign& dIn)
{
    LateDesign d = dIn;
    if (designed && !applyingHeld && running)
    {
        if (d.lineMs != des.lineMs || d.outLoopMs != des.outLoopMs || d.bloomLengthMs != des.bloomLengthMs)
        {
            held = true;
            heldLineMs = d.lineMs;
            heldOutLoopMs = d.outLoopMs;
            heldBloomLengthMs = d.bloomLengthMs;
            restSamples = 0;
            d.lineMs = des.lineMs;
            d.outLoopMs = des.outLoopMs;
            d.bloomLengthMs = des.bloomLengthMs;
        }
        else
            held = false;
    }
    else if (!running)
        held = false;
    const bool instant = !designed || !running; // nothing playing: no fades
    const bool linesChanged = !designed || d.lineMs != des.lineMs || d.lineSpread != des.lineSpread
                              || d.allpassRatio != des.allpassRatio || d.seed != des.seed;
    des = d;
    des.sampleRate = sr;
    if (linesChanged) designLines();
    designLoss();
    designTaps();
    lpCoef = float(1.0 - std::exp(-2.0 * kPi * des.hfHz / sr));
    // input diffusers: always dense (the tail is close to Gaussian from the start), Diffusion adds a little
    const double dms[6] = { 0.13, 0.21, 0.34, 0.55, 0.79, 1.0 };
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 6; ++i)
        {
            auto& a = diff[c][(size_t) i];
            a.len = std::max(1, int(des.diffusionMs * dms[i] * sr / 1000.0 * (c ? 1.07 : 1.0)));
            a.g = float(0.55 + 0.2 * std::clamp(des.diffusion, 0.0, 1.0)) * (i & 1 ? -1.0f : 1.0f);
        }
    for (auto& l : lines) l.ap.g = float(des.allpassGain);
    // group coupling: share of energy that changes sides per pass, from a time constant
    {
        double meanLen = 0;
        for (auto& l : lines) meanLen += double(l.lenTarget) + double(l.ap.len);
        meanLen /= N;
        const double rho = std::clamp(1.0 - std::exp(-meanLen / sr * 1000.0 / std::max(1.0, des.crossTauMs)), 0.0, 0.5);
        xs = float(std::sqrt(rho));
        xc = float(std::sqrt(1.0 - rho));
    }
    // output weights: lines fed by the left input (even) lean to the left output
    const float lam = float(std::clamp(des.lean, 0.0, 0.95));
    for (int k = 0; k < N; ++k)
    {
        const bool even = (k & 1) == 0;
        outWL[(size_t) k] = hadamardSign(5, k) * std::sqrt((even ? 1 + lam : 1 - lam) / float(N));
        outWR[(size_t) k] = hadamardSign(10, k) * std::sqrt((even ? 1 - lam : 1 + lam) / float(N));
    }
    // modulation
    for (int k = 0; k < N; ++k)
    {
        auto& l = lines[(size_t) k];
        const double rate = des.modRateHz * (0.65 + 0.7 * double(kOrder[k]) / (N - 1));
        l.modInc = float(2 * kPi * rate / sr);
        l.rndInc = float(rate / sr);
    }
    for (int s = 0; s < kMaxSets; ++s)
        rotSpeed[(size_t) s] = float(2 * kPi * des.rotateHz * (0.61 + 0.27 * s) / sr * 32.0);
    // output loop
    {
        const double ms[2] = { des.outLoopMs, des.outLoopMs + des.outLoopSkewMs };
        for (int c = 0; c < 2; ++c)
        {
            outLoopLen[c] = float(std::clamp(ms[c] * sr / 1000.0, 4.0, double(outLoop[c].capacity() - 8)));
            if (instant) { outLoopCur[c] = outLoopFrom[c] = outLoopLen[c]; outLoopFade[c] = 1; }
        }
        // the loop takes the energy the lines lose per pass: the difference input - output of the loss filter has
        // the amplitude 1 - g, the lost energy sqrt(1 - g^2) (scaled by their ratio at mid frequencies, mean line).
        // The loop itself decays like the reverb (gain per pass for its own length) times outLoopFb, so it never
        // rings longer than the reverb; its weight grows with the loss per pass (short decays) and fades for long ones
        double meanLen = 0;
        for (auto& l : lines) meanLen += double(l.lenTarget) + double(l.ap.len);
        meanLen /= N;
        const double tmid = std::max(0.05, 0.5 * (des.decayAt[12] + des.decayAt[15]));
        const double g = std::clamp(std::pow(10.0, -3.0 * meanLen / (sr * tmid)), 0.0, 0.9999);
        const double gLoop = std::pow(10.0, -3.0 * double(outLoopLen[0]) / (sr * tmid));
        outLoopFbF = float(std::clamp(des.outLoopFb * gLoop, 0.0, 0.9));
        outLoopG = des.outLoopMs > 0 ? float(des.outLoopGain) : 0.0f;
        // the loop re-emits energy: normalise main + loop to the energy of the main output alone, so the late
        // level law stays valid at every decay
        const double c = double(outLoopFbF);
        const double extra = double(outLoopG) * double(outLoopG) * (1.0 - g) * (1.0 - g) / (1.0 - c * c);
        outNorm = float(1.0 / std::sqrt(1.0 + extra));
    }
    if (instant)
    {
        for (auto& l : lines) l.ap.snap();
        for (auto& d : diff) for (auto& ap : d) ap.snap();
        fading[0].clear();
        fading[1].clear();
    }
    designed = true;
}

void LateField::designLines()
{
    std::vector<int> taken;
    for (int k = 0; k < N; ++k)
    {
        auto& l = lines[(size_t) k];
        // fixed offsets at irregular steps (golden ratio sequence) above a common length
        const double u = std::fmod(double(kOrder[k]) * 0.6180339887, 1.0);
        const int len = nearestPrime(std::max(64, int((des.lineMs + des.lineSpread * u) * sr / 1000.0)), taken);
        taken.push_back(len);
        l.lenTarget = float(len);
        const int apl = nearestPrime(std::max(3, int(des.allpassRatio * len)), taken);
        taken.push_back(apl);
        l.ap.len = std::min(apl, l.ap.d.capacity());
        l.rng = Rng(des.seed * 7919u + unsigned(k) * 104729u + 1u);
        l.modPhase = float(2 * kPi * l.rng.uni());
        if (!designed || !running) { l.len = l.lenFrom = l.lenTarget; l.fade = 1; }
    }
}

void LateField::designLoss()
{
    double target[GraphicEq::kGrid], gains[GraphicEq::kBands];
    for (auto& l : lines)
    {
        const double D = double(l.lenTarget) + double(l.ap.len);
        for (int g = 0; g < GraphicEq::kGrid; ++g)
            target[g] = -60.0 * D / (sr * std::max(0.05, des.decayAt[(size_t) g]));
        double want[GraphicEq::kGrid];
        std::copy(target, target + GraphicEq::kGrid, want);
        for (int it = 0; it < 3; ++it)
        {
            geq.solve(want, gains);
            geq.apply(gains, l.loss);
            for (int g = 0; g < GraphicEq::kGrid; ++g)
            {
                const double f = std::min(GraphicEq::gridFreq(g), 0.47 * sr);
                const double got = 20.0 * std::log10(l.loss.magnitude(f, sr));
                want[g] += target[g] - got;
            }
        }
        // never gain: the loss must stay below 0 dB everywhere
        double worst = -1e9;
        for (int g = 0; g < GraphicEq::kGrid; ++g)
            worst = std::max(worst, 20.0 * std::log10(l.loss.magnitude(std::min(GraphicEq::gridFreq(g), 0.47 * sr), sr)));
        if (worst > -0.001)
        {
            for (auto& x : gains) x -= (worst + 0.001);
            geq.apply(gains, l.loss);
        }
    }
    bank.used = lines[0].loss.used;
    for (int k = 0; k < N; ++k)
        for (int b = 0; b < bank.used; ++b)
        {
            const Biquad& q = lines[(size_t) k].loss.s[(size_t) b];
            bank.b0[b][k] = q.b0; bank.b1[b][k] = q.b1; bank.b2[b][k] = q.b2; bank.a1[b][k] = q.a1; bank.a2[b][k] = q.a2;
        }
}

double LateField::realisedDecay(double f) const
{
    const auto& l = lines[0];
    const double D = double(l.lenTarget) + double(l.ap.len);
    const double dbPass = 20.0 * std::log10(l.loss.magnitude(f, sr));
    return -60.0 * D / (sr * dbPass);
}

void LateField::designTaps()
{
    // decay rate at mid frequencies (grid 12 = 500 Hz, 15 = 1 kHz)
    const double tmid = std::max(0.05, 0.5 * (des.decayAt[12] + des.decayAt[15]));
    const double gamma = 2.0 * 6.9078 / tmid;
    const double b0 = std::pow(10.0, des.bloomStartDb / 10.0);
    auto B = [&](double tms) {
        const double t = std::max(0.0, tms);
        return b0 + (1.0 - b0) * (1.0 - std::exp(-std::pow(t / std::max(1.0, des.bloomTauMs), des.bloomShape)));
    };
    double meanLen = 0;
    for (auto& l : lines) meanLen += double(l.lenTarget) + double(l.ap.len);
    meanLen /= N;
    // output energy density of the network = injected energy / (N * mean loop length); keep the decay line
    // intercept independent of line lengths and sample rate (density 1 at 48 kHz)
    const double scale = std::sqrt(N * meanLen * 48000.0 / sr);
    const int sets = std::clamp(des.tapSets, 1, kMaxSets);
    const int K = kTapsPerChannel;
    for (int c = 0; c < 2; ++c)
    {
        std::vector<Tap> old = taps[c];
        taps[c].clear();
        for (int s = 0; s < sets; ++s)
        {
            Rng rng(des.seed * 31u + 977u * unsigned(c) + 13u * unsigned(s) + 5u);
            Rng rngStatic(des.seed * 31u + 977u * unsigned(c) + 5u);
            std::vector<double> t((size_t) K);
            for (int j = 0; j < K; ++j)
            {
                const float js = rngStatic.uni();
                const float jd = rng.uni();
                const double base = (j + 0.5) / K;
                const double tt = des.bloomLengthMs * std::pow(std::clamp(base + 0.4 * ((jd) - 0.5) / K, 0.0, 1.0), 1.7);
                const double ts = des.bloomLengthMs * std::pow(std::clamp(base + 0.4 * ((js) - 0.5) / K, 0.0, 1.0), 1.7);
                t[(size_t) j] = ts < des.staticMs ? ts : tt;
            }
            std::sort(t.begin(), t.end());
            for (int j = 0; j < K; ++j)
            {
                const bool isStatic = t[(size_t) j] < des.staticMs;
                if (isStatic && s > 0) continue;
                const double lo = j == 0 ? -1.0 : 0.5 * (t[(size_t) j - 1] + t[(size_t) j]);
                const double hi = j == K - 1 ? 1e9 : 0.5 * (t[(size_t) j] + t[(size_t) j + 1]);
                double w = (j == 0 ? B(hi) : B(hi) - B(lo));
                if (j == K - 1) w = 1.0 - B(lo);
                w *= std::exp(-gamma * t[(size_t) j] / 1000.0);
                Tap tap;
                tap.delay = std::clamp(int(t[(size_t) j] * sr / 1000.0), 0, histLen - 1);
                // left input feeds even lines, right input odd lines; spread over the 8 lines of its side
                const int slot = isStatic ? 0 : int((rng.next() >> 3) % 8u);
                const bool sided = t[(size_t) j] < des.sideMs;
                tap.line = 2 * ((j + slot * 3 + s) % 8) + (sided ? c : ((j & 1) ? 1 - c : c));
                tap.set = isStatic ? -1 : s;
                // second line of the same group whose L/R sign product is opposite: the tap then reaches the two
                // outputs uncorrelated
                {
                    const float prod = hadamardSign(5, tap.line) * hadamardSign(10, tap.line);
                    int pk = tap.line;
                    for (int o = 2; o < N; o += 2)
                    {
                        const int cand = (tap.line + o) % N;
                        if (hadamardSign(5, cand) * hadamardSign(10, cand) == -prod) { pk = cand; break; }
                    }
                    tap.partner = pk;
                    tap.pSign = (rng.next() & 2u) ? 1.0f : -1.0f;
                }
                const float sign = ((isStatic ? rngStatic.next() : rng.next()) & 1u) ? 1.0f : -1.0f;
                tap.target = float(sign * std::sqrt(std::max(0.0, 0.5 * w)) * scale);
                tap.gain = tap.target;
                tap.dark = float(std::clamp(des.hfAmt, 0.0, 1.0) * std::exp(-t[(size_t) j] / std::max(1.0, des.hfMs)));
                taps[c].push_back(tap);
            }
        }
        // smooth updates: taps that stay in place keep their current gain, new ones fade in from 0, the ones that
        // moved or went away fade out (at the first design all start at their gain)
        if (designed && running)
        {
            std::vector<bool> kept(old.size(), false);
            for (auto& t : taps[c])
            {
                t.gain = 0.0f;
                for (size_t i = 0; i < old.size(); ++i)
                    if (!kept[i] && old[i].delay == t.delay && old[i].line == t.line && old[i].partner == t.partner
                        && old[i].set == t.set && old[i].pSign == t.pSign)
                    {
                        t.gain = old[i].gain; kept[i] = true;
                        break;
                    }
            }
            for (size_t i = 0; i < old.size(); ++i)
                if (!kept[i] && old[i].gain != 0.0f && fading[c].size() < 4 * (size_t) kTapsPerChannel * kMaxSets)
                {
                    fading[c].push_back(old[i]);
                    fading[c].back().target = 0.0f;
                }
        }
    }
    if (sets == 1) setW = { 1, 0, 0, 0 };
}

void LateField::process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    int done = 0;
    while (done < n)
    {
        const int m = std::min(maxBlock, n - done);
        processBlock(inL + done, inR + done, outL + done, outR + done, m);
        done += m;
    }
}

void LateField::processBlock(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    if (held && (restSamples += n) >= restLen)
    {
        // the control rests: the lengths follow (one crossfade)
        LateDesign d = des;
        d.lineMs = heldLineMs;
        d.outLoopMs = heldOutLoopMs;
        d.bloomLengthMs = heldBloomLengthMs;
        held = false;
        applyingHeld = true;
        setDesign(d);
        applyingHeld = false;
    }
    running = true;
    const int sets = std::clamp(des.tapSets, 1, kMaxSets);
    const int preD = std::clamp(int(des.predelayMs * sr / 1000.0), 0, pre[0].capacity());
    const float depth = float(des.modDepthMs * sr / 1000.0);
    const float rnd = float(std::clamp(des.modRandom, 0.0, 1.0));
    // tap gains move towards their targets with a 10 ms time constant, ramped sample by sample
    const float alpha = float(1.0 - std::exp(-double(n) / (0.01 * sr)));

    // the histories slide through their buffers; only when the end is reached the last histLen samples move to the front
    if (histOff + (size_t) histLen + (size_t) n > histFull[0].size())
    {
        for (int c = 0; c < 2; ++c)
        {
            std::memmove(histFull[c].data(), histFull[c].data() + histOff, sizeof(float) * (size_t) histLen);
            std::memmove(histLp[c].data(), histLp[c].data() + histOff, sizeof(float) * (size_t) histLen);
        }
        histOff = 0;
    }
    // input stage: pre-delay, diffusion, low passed copy (into the histories)
    const float* xin[2] = { inL, inR };
    for (int c = 0; c < 2; ++c)
    {
        float* hf = histFull[c].data() + histOff + histLen;
        float* hl = histLp[c].data() + histOff + histLen;
        for (int i = 0; i < n; ++i)
        {
            pre[c].push(xin[c][i]);
            float v = preD > 0 ? pre[c].read(preD) : xin[c][i];
            for (auto& a : diff[c]) v = a.process(v);
            hf[i] = v;
            lpState[c] += lpCoef * (v - lpState[c]);
            hl[i] = lpState[c];
        }
    }
    // injection per set and line for the whole block (taps outside, samples inside)
    const size_t stride = (size_t) maxBlock;
    std::fill(injBuf.begin(), injBuf.begin() + (long) ((size_t) (sets + 1) * N * stride), 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        const float* hf = histFull[c].data() + histOff + histLen;
        const float* hl = histLp[c].data() + histOff + histLen;
        auto inject = [&](Tap& t) {
            const float* sf = hf - t.delay;
            const float* sl = hl - t.delay;
            float* d1 = injBuf.data() + ((size_t) (t.set + 1) * N + (size_t) t.line) * stride;
            float* d2 = injBuf.data() + ((size_t) (t.set + 1) * N + (size_t) t.partner) * stride;
            const float ps = t.pSign, dk = t.dark;
            const float g0 = t.gain, g1 = t.gain + alpha * (t.target - t.gain), dg = (g1 - g0) / float(n);
            for (int i = 0; i < n; ++i)
            {
                const float v = (g0 + dg * float(i)) * (sf[i] + dk * (sl[i] - sf[i]));
                d1[i] += v;
                d2[i] += ps * v;
            }
            t.gain = g1;
        };
        for (auto& t : taps[c]) inject(t);
        for (auto& t : fading[c]) inject(t);
        // faded out: gone (swap with the last, no reallocation)
        for (size_t i = 0; i < fading[c].size();)
            if (std::abs(fading[c][i].gain) < 1e-5f) { fading[c][i] = fading[c].back(); fading[c].pop_back(); }
            else ++i;
    }
    histOff += (size_t) n;

    float y[N], inj[N];
    for (int i = 0; i < n; ++i)
    {
        // rotating set weights, updated every 32 samples (every note excites a different mixture of the sets)
        if (sets > 1 && (i & 31) == 0)
        {
            float norm = 0;
            for (int s = 0; s < sets; ++s)
            {
                rotAngle[(size_t) s] += rotSpeed[(size_t) s];
                if (rotAngle[(size_t) s] > 2 * float(kPi)) rotAngle[(size_t) s] -= 2 * float(kPi);
                setW[(size_t) s] = std::sin(rotAngle[(size_t) s] + 1.3f * float(s)) + (s == 0 ? float(des.rotateBias) : 0.0f);
                norm += setW[(size_t) s] * setW[(size_t) s];
            }
            norm = 1.0f / std::sqrt(norm + 1e-3f);
            for (int s = 0; s < sets; ++s) setW[(size_t) s] *= norm;
        }
        for (int k = 0; k < N; ++k)
        {
            float v = injBuf[(size_t) k * stride + (size_t) i]; // static taps (set -1)
            if (sets > 1)
                for (int s = 0; s < sets; ++s) v += setW[(size_t) s] * injBuf[((size_t) (s + 1) * N + (size_t) k) * stride + (size_t) i];
            else
                v += injBuf[((size_t) N + (size_t) k) * stride + (size_t) i];
            inj[k] = v;
        }
        // loop
        float oL = 0, oR = 0, lostL = 0, lostR = 0, fL = 0, fR = 0;
        alignas(16) float vin[N], kept[N];
        for (int k = 0; k < N; ++k)
        {
            auto& l = lines[(size_t) k];
            if (l.len != l.lenTarget && l.fade >= 1.0f) { l.lenFrom = l.len; l.len = l.lenTarget; l.fade = 0.0f; }
            float m = 0;
            if (depth > 0)
            {
                l.modPhase += l.modInc;
                if (l.modPhase > 2 * float(kPi)) l.modPhase -= 2 * float(kPi);
                l.rndPos += l.rndInc;
                if (l.rndPos >= 1.0f) { l.rndPos -= 1.0f; l.rndA = l.rndB; l.rndB = l.rng.bi(); }
                const float sm = l.rndPos * l.rndPos * (3 - 2 * l.rndPos);
                const float r = l.rndA + (l.rndB - l.rndA) * sm;
                m = rnd >= 1.0f ? depth * r : depth * ((1 - rnd) * std::sin(l.modPhase) + rnd * r);
            }
            float v = l.delay.readSinc(std::max(4.0f, l.len - 1.0f + m));
            if (l.fade < 1.0f)
            {
                // a new length: crossfade from the old read (the loss filter already has the new design)
                const float u = l.delay.readSinc(std::max(4.0f, l.lenFrom - 1.0f + m));
                v = u + l.fade * (v - u);
                l.fade = std::min(1.0f, l.fade + fadeInc);
            }
            vin[k] = l.ap.process(v);
            kept[k] = vin[k];
        }
        // loss filters, one band of all lines at a time (each stage rounds to float like Biquad::process)
        for (int b = 0; b < bank.used; ++b)
            for (int k = 0; k < N; ++k)
            {
                const double x = kept[k];
                const double yb = bank.b0[b][k] * x + bank.z1[b][k];
                bank.z1[b][k] = bank.b1[b][k] * x - bank.a1[b][k] * yb + bank.z2[b][k];
                bank.z2[b][k] = bank.b2[b][k] * x - bank.a2[b][k] * yb;
                kept[k] = float(yb);
            }
        for (int k = 0; k < N; ++k)
        {
            const float v0 = vin[k];
            // each output's loop gathers the loss of its own line group (even = left, odd = right)
            if ((k & 1) == 0) lostL += outWL[(size_t) k] * (v0 - kept[k]);
            else lostR += outWR[(size_t) k] * (v0 - kept[k]);
            const float v = kept[k] + inj[k]; // fresh energy enters at the line output: it is heard at its tap time
            y[k] = v;
            oL += outWL[(size_t) k] * kept[k];
            oR += outWR[(size_t) k] * kept[k];
            fL += outWL[(size_t) k] * inj[k];
            fR += outWR[(size_t) k] * inj[k];
        }
        if (outLoopG != 0.0f)
        {
            float r[2];
            for (int c = 0; c < 2; ++c)
            {
                if (outLoopCur[c] != outLoopLen[c] && outLoopFade[c] >= 1.0f)
                {
                    outLoopFrom[c] = outLoopCur[c]; outLoopCur[c] = outLoopLen[c]; outLoopFade[c] = 0.0f;
                }
                r[c] = outLoop[c].readLinear(outLoopCur[c] - 1.0f);
                if (outLoopFade[c] < 1.0f)
                {
                    const float u = outLoop[c].readLinear(outLoopFrom[c] - 1.0f);
                    r[c] = u + outLoopFade[c] * (r[c] - u);
                    outLoopFade[c] = std::min(1.0f, outLoopFade[c] + fadeInc);
                }
            }
            const float a = lostL + outLoopFbF * r[0];
            const float b = lostR + outLoopFbF * r[1];
            outLoop[0].push(a);
            outLoop[1].push(b);
            oL += outLoopG * a;
            oR += outLoopG * b;
            // the normalisation applies to what has passed the lines (recirculated energy and loop), not to the
            // fresh injection: the onset is not touched by energy that only arrives later
            oL *= outNorm;
            oR *= outNorm;
        }
        oL += fL;
        oR += fR;
        // mixing: Hadamard inside each group (even = left, odd = right), then a rotation between the groups
        float ye[8], yo[8];
        for (int k = 0; k < 8; ++k) { ye[k] = y[2 * k]; yo[k] = y[2 * k + 1]; }
        fwht8(ye);
        fwht8(yo);
        constexpr float s8 = 0.35355339f;
        for (int k = 0; k < 8; ++k)
        {
            const float a = s8 * ye[kPerm8[k]], b = s8 * yo[kPerm8b[k]];
            lines[(size_t) (2 * k)].delay.push(xc * a + xs * b);
            lines[(size_t) (2 * k + 1)].delay.push(xc * b - xs * a);
        }
        outL[i] = oL;
        outR[i] = oR;
    }
}

} // namespace miracle
