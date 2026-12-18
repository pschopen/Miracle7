// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: GPL-3.0-or-later
// Circular delay line with integer and band limited fractional reads.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace miracle
{
// 8 point windowed sinc (Kaiser window), 256 phases. Keeps the top octave intact when delays are modulated,
// so the high frequency decay does not depend on the sample rate.
class SincTable
{
public:
    static constexpr int kTaps = 8, kPhases = 256;
    static const SincTable& get()
    {
        static SincTable t;
        return t;
    }
    const float* phase(float frac) const noexcept
    {
        const int p = int(frac * kPhases + 0.5f);
        return &table[(size_t) (p * kTaps)];
    }

private:
    SincTable()
    {
        table.resize((size_t) ((kPhases + 1) * kTaps));
        const double beta = 7.0;
        auto bessel0 = [](double x) {
            double s = 1, t = 1;
            for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; }
            return s;
        };
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = double(p) / kPhases;
            double sum = 0;
            for (int i = 0; i < kTaps; ++i)
            {
                const double x = double(i - (kTaps / 2 - 1)) - frac; // taps at -3..4 relative to the integer part
                const double sinc = std::abs(x) < 1e-9 ? 0.97 : std::sin(3.14159265358979 * x * 0.97) / (3.14159265358979 * x);
                const double r = x / (kTaps / 2.0);
                const double w = std::abs(r) >= 1 ? 0.0 : bessel0(beta * std::sqrt(1 - r * r)) / bessel0(beta);
                table[(size_t) (p * kTaps + i)] = float(sinc * w);
                sum += sinc * w;
            }
            for (int i = 0; i < kTaps; ++i) table[(size_t) (p * kTaps + i)] = float(table[(size_t) (p * kTaps + i)] / sum);
        }
    }
    std::vector<float> table;
};

class DelayLine
{
public:
    void prepare(int maxSamples)
    {
        int n = 1;
        while (n < maxSamples + 16) n <<= 1;
        buf.assign((size_t) n, 0.0f);
        mask = n - 1;
        pos = 0;
    }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); }
    inline void push(float x) noexcept
    {
        pos = (pos + 1) & mask;
        buf[(size_t) pos] = x;
    }
    // delay in samples, >= 0 (0 = the sample just pushed)
    inline float read(int d) const noexcept { return buf[(size_t) ((pos - d) & mask)]; }
    inline float readSinc(float d) const noexcept
    {
        const int di = int(d);
        const float frac = d - float(di);
        const float* h = SincTable::get().phase(frac);
        // tap i reads the sample at delay di + i - 3 (needs di >= 3)
        float s = 0;
        const int base = pos - di + 3;
        for (int i = 0; i < SincTable::kTaps; ++i) s += h[i] * buf[(size_t) ((base - i) & mask)];
        return s;
    }
    inline float readLinear(float d) const noexcept
    {
        const int di = int(d);
        const float f = d - float(di);
        return read(di) * (1 - f) + read(di + 1) * f;
    }
    int capacity() const { return mask - 16; }

private:
    std::vector<float> buf;
    int mask = 0, pos = 0;
};

// Schroeder all pass with a fixed delay.
struct Allpass
{
    DelayLine d;
    int len = 1;
    float g = 0.5f;
    // > 0: a new len is reached by a crossfade of the two reads over this many samples (no jump, no pitch glide);
    // 0: at once
    int fadeLen = 0;
    void prepare(int maxLen) { d.prepare(maxLen); }
    inline float process(float x) noexcept
    {
        if (len != cur && fade >= 1.0f)
        {
            if (fadeLen > 0) { from = cur; fade = 0.0f; }
            cur = len;
        }
        float v = d.read(cur - 1);
        if (fade < 1.0f)
        {
            const float u = d.read(from - 1);
            v = u + fade * (v - u);
            fade = std::min(1.0f, fade + 1.0f / float(fadeLen));
        }
        const float w = x + g * v;
        d.push(w);
        return v - g * w;
    }
    // the same with the delay lengthened by extra (samples, >= 0, slowly varying)
    inline float processMod(float x, float extra) noexcept
    {
        const float v = d.readLinear(float(len - 1) + extra);
        const float w = x + g * v;
        d.push(w);
        return v - g * w;
    }
    void reset() { d.reset(); snap(); }
    void snap() { cur = len; fade = 1.0f; } // take len at once (nothing playing)

private:
    int cur = 1, from = 1; // current read length, the one faded out
    float fade = 1.0f;     // crossfade position (1 = done)
};

// small fast random generator (xorshift)
struct Rng
{
    uint32_t s = 0x12345678u;
    explicit Rng(uint32_t seed = 1) : s(seed ? seed : 1u) {}
    inline uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni() noexcept { return float(next() >> 8) * (1.0f / 16777216.0f); } // [0,1)
    inline float bi() noexcept { return 2.0f * uni() - 1.0f; }
};

} // namespace miracle
