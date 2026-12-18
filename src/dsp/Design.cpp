// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "Design.h"
#include "../../third_party/pocketfft/pocketfft_hdronly.h"
#include <algorithm>
#include <complex>

namespace qeq
{
namespace
{
    using cd = std::complex<double>;

    cd factorResponse (const Factor& f, double hz)
    {
        const cd s (0.0, 2.0 * QEQ_PI * hz);
        const double T = f.tau;
        switch (f.type)
        {
            case FactorType::Zero:        return 1.0 + s * T;
            case FactorType::Pole:        return 1.0 / (1.0 + s * T);
            case FactorType::BassNoShelf: return (1.0 + s * T) / (s * T);
            case FactorType::BassCut:     return (s * T) / (1.0 + s * T);
        }
        return 1.0;
    }

    FactorType inverseType (FactorType t)
    {
        switch (t)
        {
            case FactorType::Zero:        return FactorType::Pole;
            case FactorType::Pole:        return FactorType::Zero;
            case FactorType::BassNoShelf: return FactorType::BassCut;
            case FactorType::BassCut:     return FactorType::BassNoShelf;
        }
        return t;
    }

    bool sameTau (double a, double b) { return std::abs (a - b) <= 1e-9 * std::max (a, b); }

    size_t nextPow2 (double x)
    {
        size_t n = 1;
        while ((double) n < x) n <<= 1;
        return n;
    }
}

RefMode effectiveRef (const Curve& c)
{
    for (auto& f : c.factors)
        if (f.type == FactorType::BassNoShelf || f.type == FactorType::BassCut)
            return RefMode::At1kHz; // DC normalisation impossible
    return c.ref;
}

double curveMagnitudeAtRef (const Curve& c)
{
    if (effectiveRef (c) == RefMode::None)
        return 1.0;
    cd h = 1.0;
    for (auto& f : c.factors) h *= factorResponse (f, 1000.0);
    return std::abs (h);
}

NetCurve makeNet (const Curve& applied, const Curve& wanted)
{
    NetCurve n;
    std::vector<Factor> all = wanted.factors;
    for (auto f : applied.factors)
        all.push_back ({ inverseType (f.type), f.tau });

    // cancel identical opposite pairs
    std::vector<bool> dead (all.size(), false);
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (dead[i]) continue;
        for (size_t j = i + 1; j < all.size(); ++j)
        {
            if (dead[j]) continue;
            if (all[j].type == inverseType (all[i].type) && sameTau (all[i].tau, all[j].tau))
            {
                dead[i] = dead[j] = true;
                break;
            }
        }
    }
    for (size_t i = 0; i < all.size(); ++i)
        if (! dead[i] && all[i].tau > 0)
            n.factors.push_back (all[i]);

    n.scale = curveMagnitudeAtRef (applied) / curveMagnitudeAtRef (wanted);

    int noShelf = 0;
    for (auto& f : n.factors)
        if (f.type == FactorType::BassNoShelf) ++noShelf;
    n.needsInfrasonicLimit = noShelf > 0;
    return n;
}

double idealMagnitude (const NetCurve& n, double hz)
{
    if (hz <= 0.0)
    {
        if (n.needsInfrasonicLimit) return INFINITY;
        for (auto& f : n.factors)
            if (f.type == FactorType::BassCut) return 0.0;
        return n.scale;
    }
    cd h = n.scale;
    for (auto& f : n.factors) h *= factorResponse (f, hz);
    return std::abs (h);
}

int infrasonicOrder (const NetCurve& n)
{
    int k = 0;
    for (auto& f : n.factors)
        if (f.type == FactorType::BassNoShelf) ++k;
    return k > 0 ? k + 3 : 0; // always leaves 3 zeros at DC
}

double targetMagnitude (const NetCurve& n, double hz, double infrasonicHz)
{
    if (! n.needsInfrasonicLimit)
        return idealMagnitude (n, hz);
    if (hz <= 0.0) return 0.0;
    const int order = infrasonicOrder (n);
    const double r = infrasonicHz / hz;
    return idealMagnitude (n, hz) / std::sqrt (1.0 + std::pow (r, 2.0 * order)); // Butterworth magnitude
}

int blockSizeForRate (double fs, bool lowLatency)
{
    int b = 4096;
    if (fs <= 50000.0)       b = 512;
    else if (fs <= 100000.0) b = 1024;
    else if (fs <= 200000.0) b = 2048;
    return lowLatency ? b / 4 : b;
}

DesignResult designMinimumPhase (const NetCurve& n, double fs, double infrasonicHz)
{
    DesignResult res;
    res.sampleRate = fs;

    if (n.factors.empty())
    {
        res.ir = { (float) n.scale };
        res.fftSize = 1;
        return res;
    }

    // Zeros at DC in the target magnitude are realised exactly as first-order digital
    // high-pass sections (1 - z^-1) / (1 - a z^-1), each with its pole placed at the
    // matching analog corner. Their exact magnitude is divided out of the target first,
    // leaving a smooth, nearly flat remainder without singularities, whose real cepstrum
    // converges quickly. The sections are then applied to the minimum-phase remainder
    // in the time domain. Result: exact magnitude, minimum phase.
    std::vector<double> hpCornersHz;
    double maxPoleTau = 0.0;
    for (auto& f : n.factors)
    {
        if (f.type == FactorType::BassCut) hpCornersHz.push_back (tauToHz (f.tau));
        if (f.type == FactorType::Pole || f.type == FactorType::BassCut)
            maxPoleTau = std::max (maxPoleTau, f.tau);
    }
    if (n.needsInfrasonicLimit)
        for (int i = 0; i < 3; ++i) hpCornersHz.push_back (infrasonicHz);

    std::vector<double> hpPole;
    for (double fc : hpCornersHz) hpPole.push_back (std::exp (-2.0 * QEQ_PI * fc / fs));

    auto hpSectionsMag = [&] (double hz)
    {
        const double w = 2.0 * QEQ_PI * hz / fs;
        const double num = 2.0 * std::sin (0.5 * w);
        double m = 1.0;
        for (double a : hpPole)
            m *= num / std::sqrt (1.0 - 2.0 * a * std::cos (w) + a * a);
        return m;
    };

    double dur = std::max (0.02, 30.0 * maxPoleTau);
    if (n.needsInfrasonicLimit)
        dur = std::max (dur, 16.0 / infrasonicHz);

    size_t N = nextPow2 (fs * dur * 4.0);
    N = std::clamp<size_t> (N, (size_t) 1 << 16, (size_t) 1 << 23);
    const size_t H = N / 2 + 1;

    const bool hasDcZeros = ! hpPole.empty();
    auto reduced = [&] (double hz) { return targetMagnitude (n, hz, infrasonicHz) / hpSectionsMag (hz); };

    using namespace pocketfft;
    const shape_t shape { N };
    const stride_t sd { sizeof (double) }, sc { sizeof (cd) };

    std::vector<cd> spec (H);
    for (size_t k = 0; k < H; ++k)
    {
        const double hz = k == 0 ? (hasDcZeros ? 1e-3 : 0.0) : (double) k * fs / (double) N;
        double m = hasDcZeros ? reduced (hz) : targetMagnitude (n, hz, infrasonicHz);
        if (! std::isfinite (m) || m <= 0.0) m = 1e-300;
        spec[k] = std::log (m);
    }

    std::vector<double> cep (N);
    c2r (shape, sc, sd, 0, BACKWARD, spec.data(), cep.data(), 1.0 / (double) N);
    for (size_t i = 1; i < N / 2; ++i) cep[i] *= 2.0;
    for (size_t i = N / 2 + 1; i < N; ++i) cep[i] = 0.0;
    r2c (shape, sd, sc, 0, FORWARD, cep.data(), spec.data(), 1.0);
    for (auto& v : spec) v = std::exp (v);

    std::vector<double> h (N);
    c2r (shape, sc, sd, 0, BACKWARD, spec.data(), h.data(), 1.0 / (double) N);

    // apply the high-pass sections (exact, in time domain)
    for (double a : hpPole)
    {
        double xPrev = 0.0, yPrev = 0.0;
        for (size_t i = 0; i < N; ++i)
        {
            const double x = h[i];
            const double y = x - xPrev + a * yPrev;
            xPrev = x; yPrev = y; h[i] = y;
        }
    }

    // choose length: smallest power of two with discarded tail energy < -120 dB
    double total = 0.0;
    for (size_t i = 0; i < N; ++i) total += h[i] * h[i];
    std::vector<double> tailFrom (N + 1, 0.0);
    for (size_t i = N; i-- > 0;) tailFrom[i] = tailFrom[i + 1] + h[i] * h[i];

    // The discarded tail must be negligible both overall and against the quietest part of the
    // audio band (curves with large ultrasonic gain otherwise under-resolve the bass region).
    // By Parseval, the mean spectral error power equals the tail energy (per bin, with H in the
    // FFT scaling below), so 1e-11 * min|H|^2 keeps the error well under 0.001 dB.
    double minMag = 1e300;
    for (double hz = 20.0; hz <= std::min (20000.0, 0.45 * fs); hz *= 1.02)
        minMag = std::min (minMag, targetMagnitude (n, hz, infrasonicHz));
    const double limit = std::min (total * 1e-12, minMag * minMag * 1e-11);
    size_t L = 64;
    while (L < N / 2 && tailFrom[L] > limit) L <<= 1;

    res.tailDb = 10.0 * std::log10 (std::max (1e-300, tailFrom[L] / total));
    res.fftSize = (int) N;
    res.ir.resize (L);
    const size_t fade = std::max<size_t> (1, L / 32);
    for (size_t i = 0; i < L; ++i)
    {
        double w = 1.0;
        if (i >= L - fade)
            w = 0.5 * (1.0 + std::cos (QEQ_PI * (double) (i - (L - fade)) / (double) fade));
        res.ir[i] = (float) (h[i] * w);
    }
    return res;
}
}
