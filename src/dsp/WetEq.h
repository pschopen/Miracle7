// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Five band equaliser on the reverb signal: low shelf, three peaking bands, high shelf.
// Settings glide (about 15 ms) and the coefficients follow every kStep samples, so moving a band does not click.
#pragma once

#include "Filters.h"
#include <algorithm>
#include <cmath>

namespace miracle
{
class WetEq
{
public:
    static constexpr int kBands = 5;

    void prepare(double sampleRate)
    {
        sr = sampleRate;
        glide = std::exp(-double(kStep) / (0.015 * sr));
        for (int b = 0; b < kBands; ++b)
        {
            cur[b] = target[b];
            settled[b] = true;
            design(b);
            for (auto& q : bq[b]) q.reset();
        }
        count = 0;
    }

    /** Band settings (frequency in Hz, gain in dB, q for the peaking bands 1..3). */
    void set(int band, double hz, double gainDb, double q)
    {
        target[band] = { std::log(std::clamp(hz, 10.0, 0.45 * sr)), gainDb, std::log(std::clamp(q, 0.05, 40.0)) };
    }

    void process(float* l, float* r, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            if (count == 0)
                follow();
            count = (count + 1) % kStep;
            float a = l[i], b = r[i];
            for (int k = 0; k < kBands; ++k)
                if (on[k])
                {
                    a = bq[k][0].process(a);
                    b = bq[k][1].process(b);
                }
            l[i] = a;
            r[i] = b;
        }
    }

    /** Magnitude (dB) of the target settings at f, for the display. */
    double responseDb(double f) const
    {
        double db = 0;
        for (int b = 0; b < kBands; ++b)
        {
            Biquad q;
            designInto(q, b, target[b], 48000.0);
            db += 20.0 * std::log10(std::max(1e-9, q.magnitude(f, 48000.0)));
        }
        return db;
    }

    /** Magnitude (dB) of one band with the given settings, for the display. */
    static double bandDb(int band, double hz, double gainDb, double q, double f)
    {
        Biquad bqd;
        designInto(bqd, band, { std::log(hz), gainDb, std::log(q) }, 48000.0);
        return 20.0 * std::log10(std::max(1e-9, bqd.magnitude(f, 48000.0)));
    }

private:
    static constexpr int kStep = 32;
    struct State { double lnHz = std::log(1000.0), db = 0, lnQ = std::log(0.7); };

    static void designInto(Biquad& q, int b, const State& s, double sr)
    {
        const double f = std::exp(s.lnHz);
        if (b == 0)
            q.lowShelf(f, s.db, sr);
        else if (b == kBands - 1)
            q.highShelf(f, s.db, sr);
        else
            q.peaking(f, std::exp(s.lnQ), s.db, sr);
    }

    void design(int b)
    {
        // a band at 0 dB is the identity: it is skipped and its state cleared (it restarts without a step)
        on[b] = std::abs(cur[b].db) > 1e-4 || std::abs(target[b].db) > 1e-4;
        if (! on[b])
        {
            for (auto& q : bq[b]) q.reset();
            return;
        }
        Biquad d;
        designInto(d, b, cur[b], sr);
        for (auto& q : bq[b])
        {
            q.b0 = d.b0; q.b1 = d.b1; q.b2 = d.b2; q.a1 = d.a1; q.a2 = d.a2;
        }
    }

    void follow()
    {
        for (int b = 0; b < kBands; ++b)
        {
            State& c = cur[b];
            const State& t = target[b];
            if (std::abs(c.lnHz - t.lnHz) < 1e-5 && std::abs(c.db - t.db) < 1e-4 && std::abs(c.lnQ - t.lnQ) < 1e-5)
            {
                if (! settled[b])
                {
                    c = t;
                    design(b);
                    settled[b] = true;
                }
                continue;
            }
            settled[b] = false;
            c.lnHz = t.lnHz + glide * (c.lnHz - t.lnHz);
            c.db = t.db + glide * (c.db - t.db);
            c.lnQ = t.lnQ + glide * (c.lnQ - t.lnQ);
            design(b);
        }
    }

    double sr = 48000, glide = 0;
    State target[kBands], cur[kBands];
    Biquad bq[kBands][2];
    bool on[kBands] {}, settled[kBands] {};
    int count = 0;
};
} // namespace miracle
