// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EarlyField.h"
#include "Model.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace miracle
{
EarlyPattern makeEarlyPattern(double focus, double lead, double spread)
{
    const auto& m = model::earlyGen();
    EarlyPattern p;
    lead = std::max(5.0, lead);     // rise time before the focus (ms for 60 dB)
    spread = std::max(5.0, spread); // fall time after the focus (ms for 60 dB)
    const double G = m.lvl0 + m.lvlFocus * focus + m.lvlLead * std::log(lead / 100.0) + m.lvlSpread * std::log(spread / 100.0);
    p.levelDb = G;
    // time of the focus (between clusters for a fractional focus)
    const int K = EarlyGenModel::kClusters;
    const double fc = std::clamp(focus, -1.0, double(K - 1));
    const int fi = std::clamp(int(std::floor(fc)), 0, K - 2);
    const double tf = fc < 0 ? model::clusterMs(m, 0) + fc * (model::clusterMs(m, 1) - model::clusterMs(m, 0))
                             : model::clusterMs(m, fi) + (fc - fi) * (model::clusterMs(m, fi + 1) - model::clusterMs(m, fi));
    for (int n = 0; n < K; ++n)
    {
        // two sided exponential in time around the focus
        const double dt = model::clusterMs(m, n) - tf;
        const double L = G - 60.0 * (dt >= 0 ? dt / spread : -dt / lead) + (n % 2 ? m.cross : 0.0);
        if (L < G - 45) continue;
        const float t0 = float(model::clusterMs(m, n)), t1 = float(t0 + m.rise), t2 = float(t1 + m.hold);
        const float t3 = float(t2 + m.knee / m.decay), t4 = float(t3 + (45.0 - m.knee) / m.decay2);
        const float l = float(L);
        std::vector<EarlySegment> segs = { { t0, t1, l - 12.0f, l, 1.0f, n }, { t1, t2, l, l, 1.0f, n },
                                           { t2, t3, l, l - float(m.knee), 1.0f, n }, { t3, t4, l - float(m.knee), l - 45.0f, 0.5f, n } };
        for (int path : (n % 2 ? std::array<int, 2>{ 1, 2 } : std::array<int, 2>{ 0, 3 }))
            for (auto& sgm : segs) p.path[(size_t) path].push_back(sgm);
    }
    // diffuse part
    const float f0 = float(model::clusterMs(m, 0)), f1 = f0 + 250.0f;
    const float d0 = float(G + m.floor), d1 = float(G + m.floor - m.floorSlope * 250.0);
    for (int path = 0; path < 4; ++path)
        p.path[(size_t) path].push_back({ f0, f1, d0 + (path == 1 || path == 2 ? float(m.cross) : 0.0f), d1, 0.4f });
    return p;
}

void EarlyField::prepare(double sampleRate, int maxBlock)
{
    sr = sampleRate;
    blockMax = std::max(16, maxBlock);
    histLen = int(0.8 * sr) + 8;
    for (auto& h : hist) h.assign((size_t) (2 * histLen + blockMax), 0.0f);
    for (auto& b : pathBuf) b.assign((size_t) blockMax, 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        for (auto& a : fill[c]) a.prepare(64);
        bass[c].feed.prepare(int(0.2 * sr));
        for (auto& a : bass[c].ap) a.prepare(int(0.08 * sr));
        for (auto& l : bass[c].line) l.prepare(int(0.12 * sr));
    }
    setDesign(des);
    reset();
}

void EarlyField::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        std::fill(hist[c].begin(), hist[c].end(), 0.0f);
        histOff = 0;
        for (auto& a : fill[c]) a.reset();
        cut[c].reset();
        baseHp[c].reset();
        bass[c].lp.reset();
        bass[c].feed.reset();
        for (auto& a : bass[c].ap) a.reset();
        for (auto& l : bass[c].line) l.reset();
    }
}

void EarlyField::setPattern(const EarlyPattern& p)
{
    pattern = p;
    updateBassGain();
    buildTaps();
}

void EarlyField::setDesign(const EarlyDesign& d)
{
    const bool rebuild = d.pulsesPerSecond != des.pulsesPerSecond || d.seed != des.seed;
    des = d;
    for (int c = 0; c < 2; ++c)
    {
        if (des.crossHpHz > 0) crossHp[c].highpass(des.crossHpHz, 0.707, sr);
        cut[c].used = des.cutHz > 0 ? 1 : 0;
        if (des.cutHz > 0) cut[c].s[0].lowpass(std::min(des.cutHz, 0.45 * sr), des.cutQ, sr);
        // fillers: two very short all passes (< 0.25 ms) that densify the pulses without blurring onsets
        fill[c][0].len = std::max(1, int(0.00011 * sr) + c);
        fill[c][1].len = std::max(1, int(0.00019 * sr) + 1 - c);
        fill[c][0].g = 0.5f;
        fill[c][1].g = -0.45f;
        baseHp[c].used = des.baseHpHz > 0 ? 1 : 0;
        if (des.baseHpHz > 0) baseHp[c].s[0].highpass(des.baseHpHz, 0.707, sr);
        // bass bloom
        auto& b = bass[c];
        b.lp.used = 3;
        b.lp.s[0].lowpass(des.bassHz, 0.54, sr);
        b.lp.s[1].lowpass(des.bassHz, 1.31, sr);
        b.lp.s[2].highpass(des.bassHpHz, 0.707, sr);
        // 8 lines of 41..89 ms: dense enough low modes (fixed modes would colour every setting alike)
        const double ms[8] = { 41.3, 47.9, 53.1, 59.7, 66.1, 73.3, 80.9, 88.7 };
        double meanLen = 0;
        for (int i = 0; i < 8; ++i)
        {
            b.len[(size_t) i] = int((ms[i] + 1.7 * c) * sr / 1000.0);
            meanLen += b.len[(size_t) i];
        }
        meanLen /= 8;
        b.g = float(std::pow(10.0, -3.0 * meanLen / (sr * std::max(0.1, des.bassDecayS))));
        // feed: a delay, then three all passes that spread the onset over ~100 ms without colouring it
        b.feedD = std::max(1, int(des.bassStartMs * sr / 1000.0));
        for (int i = 0; i < 3; ++i)
        {
            b.ap[(size_t) i].len = std::max(1, int((des.bassApMs[i] + 0.9 * c) * sr / 1000.0));
            b.ap[(size_t) i].g = float(des.bassApG);
        }
    }
    bassOn = des.bassDb > -60;
    // level: network output energy density ~ 1/(4*len); compensate so bassDb is the level of the
    // bloom relative to an early field of unit energy density (the engine sets the absolute level)
    updateBassGain();
    bassModS = float(std::max(0.0, des.bassModMs) * sr / 1000.0);
    lfoInc = 2.0 * kPi * des.varHz / sr;
    if (rebuild) buildTaps();
}

void EarlyField::updateBassGain()
{
    // the bloom keeps its balance with the reflections: it follows the level of the pattern (relative to -17 dB)
    const double lin = std::pow(10.0, (des.bassDb + pattern.levelDb + 17.0) / 20.0);
    bassOwn = float(lin);
    bassCross = float(lin * std::pow(10.0, des.bassCrossDb / 20.0));
}

void EarlyField::buildTaps()
{
    // per path: the summed energy envelope of all segments (0.1 ms grid), then ONE velvet pulse train over it.
    // e(t) = 10^(db/10) energy per 1/96000 s; a pulse carries e(t) * 96000 / density whatever the sample rate (a
    // reflection is a fixed gain, so the level does not depend on the sample rate). Quiet stretches (more than 20 dB
    // below the loudest point) get a third of the density, anything 45 dB below is left out.
    for (auto& t : taps) t.clear();
    constexpr double res = 0.1; // ms
    for (int p = 0; p < 4; ++p)
    {
        const int inCh = p / 2, outCh = p % 2;
        Rng rng(des.seed * 2654435761u + unsigned(p) * 40503u + 17u);
        double tEnd = 0;
        for (const auto& sg : pattern.path[(size_t) p]) tEnd = std::max(tEnd, double(sg.t1));
        const int nGrid = int(tEnd / res) + 2;
        std::vector<double> env((size_t) nGrid, 0.0), clE((size_t) nGrid, 0.0);
        double eCl[EarlyGenModel::kClusters] = {};
        double tCl[EarlyGenModel::kClusters];
        for (auto& x : tCl) x = 1e9;
        for (const auto& sg : pattern.path[(size_t) p])
        {
            const double dur = sg.t1 - sg.t0;
            if (dur <= 0) continue;
            for (int i = std::max(0, int(sg.t0 / res)); i <= int(sg.t1 / res) && i < nGrid; ++i)
            {
                const double t = i * res;
                if (t < sg.t0 || t > sg.t1) continue;
                const double e = std::pow(10.0, (sg.db0 + (sg.db1 - sg.db0) * (t - sg.t0) / dur) / 10.0);
                env[(size_t) i] += e;
                if (sg.cluster >= 0)
                {
                    clE[(size_t) i] += e;
                    eCl[sg.cluster] += e * res * 96.0;
                    tCl[sg.cluster] = std::min(tCl[sg.cluster], double(sg.t0));
                }
            }
        }
        const auto& gm = model::earlyGen();
        const double peak = *std::max_element(env.begin(), env.end());
        if (peak <= 0) continue;
        double t = 0;
        while (t < tEnd)
        {
            const double e0 = env[(size_t) std::min(nGrid - 1, int(t / res))];
            const double rel = e0 / peak;
            const double dens = des.pulsesPerSecond * (rel > 0.01 ? 1.0 : 0.25);
            const double step = 1000.0 / dens;
            const double tp = t + step * rng.uni();
            t += step;
            const double e = env[(size_t) std::min(nGrid - 1, int(tp / res))];
            if (e < peak * 3.2e-5) continue; // -45 dB
            // the fixed room reflections carry part of the cluster energy: the noise keeps the rest
            const double clShare = std::min(1.0, clE[(size_t) std::min(nGrid - 1, int(tp / res))] / std::max(1e-30, e));
            const double keep = 1.0 - gm.fixedShare * clShare;
            const float g = float(std::sqrt(e * keep * 96000.0 / dens)) * ((rng.next() & 1u) ? 1.0f : -1.0f);
            Tap tap{ std::min(histLen - 1, int(tp * sr / 1000.0)), g };
            const double ramp = std::clamp((tp - des.varStartMs) / std::max(1.0, des.varRampMs), 0.0, 1.0);
            const bool own = p == 0 || p == 3;
            const double v = std::clamp(des.var0 + (own ? des.var1 : des.var1x) * ramp, 0.0, 0.95);
            tap.a = float(std::sqrt(1.0 - v));
            tap.b = float(std::sqrt(v));
            tap.c = float(std::sqrt(v)) * ((rng.next() & 4u) ? 1.0f : -1.0f);
            // the reflections of one cluster vary together (one slow variation per cluster): from note to note a
            // cluster changes as a whole (few independent components, local in time)
            int cn = 0;
            for (int q = 0; q < EarlyGenModel::kClusters; ++q)
                if (tCl[q] <= tp && (tCl[cn] > tp || tCl[q] >= tCl[cn])) cn = q;
            tap.k = cn % 8;
            (void) rng.next();
            taps[p].push_back(tap);
        }
        // the virtual room: each cluster on this path is a wall reflection (at the peak of the cluster) with its
        // floor bounce, a facet and a diffracting edge of that wall; fixed from note to note
        for (int cn = 0; cn < EarlyGenModel::kClusters; ++cn)
        {
            if (eCl[cn] <= 0 || tCl[cn] > 1e8) continue;
            const int side = cn % 2;
            const double P = gm.directM + gm.pathM[cn];
            const double floorMs = 1000.0 * (std::hypot(P, gm.sourceH + gm.listenerH) - std::hypot(P, gm.sourceH - gm.listenerH)) / 343.0;
            const double dly[4] = { 0.0, floorMs, 2000.0 * gm.facetM[side] / 343.0, 2000.0 * gm.edgeM[side] / 343.0 };
            const double amp[4] = { 1.0, gm.floorGain, gm.facetGain, gm.edgeGain };
            double wsum = 0;
            for (double a : amp) wsum += a * a;
            const double t0 = tCl[cn] + gm.rise;
            for (int k = 0; k < 4; ++k)
            {
                Tap tap{ std::min(histLen - 1, int((t0 + dly[k]) * sr / 1000.0)),
                         float(amp[k] * std::sqrt(gm.fixedShare * eCl[cn] / wsum)) };
                tap.a = float(std::sqrt(1.0 - des.var0));
                tap.b = float(std::sqrt(des.var0));
                tap.c = 0.0f;
                tap.k = k;
                taps[p].push_back(tap);
            }
        }
        (void) inCh; (void) outCh;
        tapDelay[p].clear();
        for (const auto& t : taps[p]) tapDelay[p].push_back(t.delay);
        tapEff[p].assign(taps[p].size(), 0.0f);
    }
}

void EarlyField::process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    int done = 0;
    while (done < n)
    {
        const int m = std::min(blockMax, n - done);
        processBlock(inL + done, inR + done, outL + done, outR + done, m);
        done += m;
    }
}

void EarlyField::processBlock(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
{
    // slow variation: current tap gains, once per block
    lfoPhase += lfoInc * double(n);
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 8; ++k)
            bassMod[c][k] = 0.25f * bassModS * (1.0f + float(std::sin(lfoPhase * (0.6 + 0.11 * k) + 1.3 * k + 0.7 * c)));
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 3; ++k)
            bassApMod[c][k] = 0.5f * float(k) * bassModS * (1.0f + float(std::sin(lfoPhase * (0.9 + 0.17 * k) + 2.1 * k + 1.1 * c))); // first one fixed
    for (int k = 0; k < 8; ++k)
    {
        const double ph = lfoPhase * (0.7 + 0.09 * k) + 0.79 * k;
        lfoC[k] = float(std::cos(ph));
        lfoS[k] = float(std::sin(ph));
    }
    for (int p = 0; p < 4; ++p)
        for (size_t j = 0; j < taps[p].size(); ++j)
        {
            const auto& t = taps[p][j];
            tapEff[p][j] = t.gain * (t.a + t.b * lfoC[t.k] + t.c * lfoS[t.k]);
        }
    // the reflections: a sparse FIR per path, taps outside, samples inside (contiguous, vectorisable)
    const float* xin[2] = { inL, inR };
    if (histOff + (size_t) histLen + (size_t) n > hist[0].size())
    {
        for (auto& hb : hist) std::memmove(hb.data(), hb.data() + histOff, sizeof(float) * (size_t) histLen);
        histOff = 0;
    }
    for (int c = 0; c < 2; ++c) std::copy(xin[c], xin[c] + n, hist[c].begin() + (long) (histOff + (size_t) histLen));
    for (int p = 0; p < 4; ++p)
    {
        float* out = pathBuf[p].data();
        std::fill(out, out + n, 0.0f);
        const float* h = hist[p / 2].data() + histOff + histLen;
        const int* del = tapDelay[p].data();
        const float* g = tapEff[p].data();
        const size_t nt = tapDelay[p].size();
        for (size_t j = 0; j < nt; ++j)
        {
            const float* src = h - del[j];
            const float gj = g[j];
            for (int i = 0; i < n; ++i) out[i] += gj * src[i];
        }
    }
    histOff += (size_t) n;

    for (int i = 0; i < n; ++i)
    {
        float po[4] = { pathBuf[0][(size_t) i], pathBuf[1][(size_t) i], pathBuf[2][(size_t) i], pathBuf[3][(size_t) i] };
        const float x[2] = { inL[i], inR[i] };
        if (des.crossHpHz > 0) { po[1] = crossHp[0].process(po[1]); po[2] = crossHp[1].process(po[2]); }
        float o[2] = { po[0] + po[2], po[1] + po[3] };
        for (int c = 0; c < 2; ++c)
        {
            float v = o[c];
            for (auto& a : fill[c]) v = a.process(v);
            o[c] = baseHp[c].process(cut[c].process(v));
        }
        if (bassOn)
        {
            float bo[2], bx[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& b = bass[c];
                b.feed.push(b.lp.process(x[c]));
                float fin = b.feed.read(b.feedD);
                for (int k = 0; k < 3; ++k) fin = b.ap[(size_t) k].processMod(fin, bassApMod[c][k]);
                float y[8];
                for (int k = 0; k < 8; ++k)
                    y[k] = b.line[(size_t) k].readLinear(float(b.len[(size_t) k] - 1) + bassMod[c][k]) * b.g
                           + ((k & 1) ? -fin : fin); // heard at once
                // 8 point Hadamard / sqrt(8), rotated by one line
                float h[8] = { y[0], y[1], y[2], y[3], y[4], y[5], y[6], y[7] };
                for (int st = 1; st < 8; st <<= 1)
                    for (int i0 = 0; i0 < 8; i0 += st << 1)
                        for (int j = i0; j < i0 + st; ++j) { const float a = h[j], bb = h[j + st]; h[j] = a + bb; h[j + st] = a - bb; }
                constexpr float s8 = 0.35355339f;
                for (int k = 0; k < 8; ++k)
                    b.line[(size_t) k].push(s8 * h[(k + 1) & 7]);
                // own side and opposite side read orthogonal combinations: uncorrelated left and right
                bo[c] = 0.35355339f * (y[0] - y[1] + y[2] - y[3] + y[4] - y[5] + y[6] - y[7]);
                bx[c] = 0.35355339f * (y[0] + y[1] - y[2] - y[3] + y[4] + y[5] - y[6] - y[7]);
            }
            o[0] += bassOwn * bo[0] + bassCross * bx[1];
            o[1] += bassOwn * bo[1] + bassCross * bx[0];
        }
        outL[i] = o[0];
        outR[i] = o[1];
    }
}

} // namespace miracle
