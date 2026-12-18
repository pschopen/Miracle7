// Miracle7 - algorithmic reverb
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Filters.h"
#include <algorithm>

namespace miracle
{
namespace
{
constexpr double kProtoDb = 6.0;
constexpr double kQ = 0.45;

// solve (A^T A + lambda I) x = A^T b for the pseudo inverse rows (small dense system, Gauss-Jordan)
std::vector<double> pseudoInverse(const std::vector<double>& A, int rows, int cols, double lambda)
{
    std::vector<double> M((size_t) (cols * cols), 0.0), P((size_t) (cols * rows), 0.0);
    for (int i = 0; i < cols; ++i)
        for (int j = 0; j < cols; ++j)
        {
            double s = 0;
            for (int r = 0; r < rows; ++r) s += A[(size_t) (r * cols + i)] * A[(size_t) (r * cols + j)];
            M[(size_t) (i * cols + j)] = s + (i == j ? lambda : 0.0);
        }
    // P = A^T
    for (int i = 0; i < cols; ++i)
        for (int r = 0; r < rows; ++r) P[(size_t) (i * rows + r)] = A[(size_t) (r * cols + i)];
    // Gauss-Jordan on [M | P]
    for (int c = 0; c < cols; ++c)
    {
        int piv = c;
        for (int r = c + 1; r < cols; ++r)
            if (std::abs(M[(size_t) (r * cols + c)]) > std::abs(M[(size_t) (piv * cols + c)])) piv = r;
        if (piv != c)
        {
            for (int j = 0; j < cols; ++j) std::swap(M[(size_t) (c * cols + j)], M[(size_t) (piv * cols + j)]);
            for (int j = 0; j < rows; ++j) std::swap(P[(size_t) (c * rows + j)], P[(size_t) (piv * rows + j)]);
        }
        const double d = M[(size_t) (c * cols + c)];
        for (int j = 0; j < cols; ++j) M[(size_t) (c * cols + j)] /= d;
        for (int j = 0; j < rows; ++j) P[(size_t) (c * rows + j)] /= d;
        for (int r = 0; r < cols; ++r)
        {
            if (r == c) continue;
            const double f = M[(size_t) (r * cols + c)];
            if (f == 0) continue;
            for (int j = 0; j < cols; ++j) M[(size_t) (r * cols + j)] -= f * M[(size_t) (c * cols + j)];
            for (int j = 0; j < rows; ++j) P[(size_t) (r * rows + j)] -= f * P[(size_t) (c * rows + j)];
        }
    }
    return P;
}
} // namespace

void GraphicEq::band(Biquad& q, int b, int used, double gainDb, double sr)
{
    if (b == 0) q.lowShelf(bandFreq(0) * 1.41, gainDb, sr, 1.0);
    else if (b == used - 1) q.highShelf(bandFreq(b) / 1.41, gainDb, sr, 1.0);
    else q.peaking(bandFreq(b), kQ, gainDb, sr);
}

void GraphicEq::prepare(double sampleRate)
{
    sr = sampleRate;
    bandsUsed = 0;
    for (int b = 0; b < kBands; ++b)
        if (bandFreq(b) < 0.45 * sr) bandsUsed = b + 1;
    // interaction matrix: dB response of each band (at kProtoDb) on the grid, normalised by kProtoDb
    std::vector<double> A((size_t) (kGrid * kBands), 0.0);
    for (int b = 0; b < bandsUsed; ++b)
    {
        Biquad q;
        band(q, b, bandsUsed, kProtoDb, sr);
        for (int g = 0; g < kGrid; ++g)
        {
            const double f = std::min(gridFreq(g), 0.47 * sr);
            A[(size_t) (g * kBands + b)] = 20.0 * std::log10(q.magnitude(f, sr)) / kProtoDb;
        }
    }
    for (int b = bandsUsed; b < kBands; ++b) A[(size_t) ((kGrid - 1) * kBands + b)] = 1e-6;
    pinv = pseudoInverse(A, kGrid, kBands, 1e-4);
}

void GraphicEq::solve(const double* targetDb, double* gainsOut) const
{
    for (int b = 0; b < kBands; ++b)
    {
        double s = 0;
        if (b < bandsUsed)
            for (int g = 0; g < kGrid; ++g) s += pinv[(size_t) (b * kGrid + g)] * targetDb[g];
        gainsOut[b] = s;
    }
}

void GraphicEq::apply(const double* gainsDb, BiquadChain<kBands>& chain) const
{
    chain.used = bandsUsed;
    for (int b = 0; b < bandsUsed; ++b) band(chain.s[(size_t) b], b, bandsUsed, gainsDb[b], sr);
}

} // namespace miracle
