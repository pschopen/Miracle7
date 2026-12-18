// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
// Basic filters: biquad (TDF-II), one pole, designs, octave graphic equaliser for loop attenuation.
#pragma once
#include <array>
#include <cmath>
#include <vector>

namespace miracle
{
constexpr double kPi = 3.14159265358979323846;

struct Biquad
{
    // double precision: the loss filters of the network sit very close to 0 dB at low frequencies, where single
    // precision coefficients are off by up to 0.1 dB per pass
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    inline float process(float xf) noexcept
    {
        const double x = xf;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return float(y);
    }
    void reset() noexcept { z1 = z2 = 0; }
    void setIdentity() noexcept { b0 = 1; b1 = b2 = a1 = a2 = 0; }

    // magnitude response (linear) at frequency f
    double magnitude(double f, double sr) const
    {
        const double w = 2.0 * kPi * f / sr;
        const double cw = std::cos(w), c2 = std::cos(2 * w), sw = std::sin(w), s2 = std::sin(2 * w);
        const double nr = b0 + b1 * cw + b2 * c2, ni = -(b1 * sw + b2 * s2);
        const double dr = 1 + a1 * cw + a2 * c2, di = -(a1 * sw + a2 * s2);
        return std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
    }

    void set(double nb0, double nb1, double nb2, double na0, double na1, double na2)
    {
        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0;
        a1 = na1 / na0; a2 = na2 / na0;
    }

    // RBJ cookbook designs
    void lowpass(double f, double q, double sr)
    {
        const double w = 2 * kPi * std::min(f, 0.49 * sr) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass(double f, double q, double sr)
    {
        const double w = 2 * kPi * std::min(f, 0.49 * sr) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void peaking(double f, double q, double gainDb, double sr)
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2 * kPi * std::min(f, 0.49 * sr) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf(double f, double gainDb, double sr, double slope = 1.0)
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2 * kPi * std::min(f, 0.49 * sr) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt((A + 1 / A) * (1 / slope - 1) + 2), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
            (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void highShelf(double f, double gainDb, double sr, double slope = 1.0)
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2 * kPi * std::min(f, 0.49 * sr) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt((A + 1 / A) * (1 / slope - 1) + 2), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
            (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
    // first order low pass as a biquad (bilinear, pre-warped)
    void lowpass1(double f, double sr)
    {
        const double k = std::tan(kPi * std::min(f, 0.49 * sr) / sr);
        set(k, k, 0, k + 1, k - 1, 0);
    }
    void highpass1(double f, double sr)
    {
        const double k = std::tan(kPi * std::min(f, 0.49 * sr) / sr);
        set(1, -1, 0, k + 1, k - 1, 0);
    }
};

// Cascade of biquads.
template <int N>
struct BiquadChain
{
    std::array<Biquad, N> s;
    int used = 0;
    inline float process(float x) noexcept
    {
        for (int i = 0; i < used; ++i) x = s[(size_t) i].process(x);
        return x;
    }
    void reset() noexcept { for (auto& b : s) b.reset(); }
    double magnitude(double f, double sr) const
    {
        double m = 1;
        for (int i = 0; i < used; ++i) m *= s[(size_t) i].magnitude(f, sr);
        return m;
    }
};

// Octave graphic equaliser (10 peaking bands, 31.25 Hz .. 16 kHz) whose band gains are solved by least squares
// so that the cascade follows a target dB curve. Used as the frequency dependent loss of each delay line.
class GraphicEq
{
public:
    static constexpr int kBands = 10;
    static constexpr int kGrid = 3 * (kBands - 1) + 1; // third octaves 31.25 Hz .. 16 kHz

    void prepare(double sampleRate);
    // targetDb: desired gain at the kGrid design frequencies (third octaves from the lowest band centre).
    // Fills the band gains (dB) of the cascade.
    void solve(const double* targetDb, double* gainsOut) const;
    void apply(const double* gainsDb, BiquadChain<kBands>& chain) const;
    static double gridFreq(int i) { return 31.25 * std::pow(2.0, i / 3.0); }
    static double bandFreq(int b) { return 31.25 * std::pow(2.0, b); }

private:
    double sr = 48000;
    int bandsUsed = kBands;
    std::vector<double> pinv; // kBands x kGrid least squares solution matrix
    // the outer bands are shelves, so the loss holds below the lowest and above the highest band
    static void band(Biquad& q, int b, int used, double gainDb, double sr);
};

// Smoothly interpolated parameter (one pole).
struct Smoothed
{
    float value = 0, target = 0, coeff = 0.999f;
    void setTime(double seconds, double sr) { coeff = float(std::exp(-1.0 / std::max(1.0, seconds * sr))); }
    void snap(float v) { value = target = v; }
    inline float next() noexcept { value = target + coeff * (value - target); return value; }
};

} // namespace miracle
