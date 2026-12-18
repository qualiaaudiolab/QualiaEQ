// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// Offline accuracy check: every library curve (as decode from Flat and as encode),
// at several sample rates. Compares realised FIR magnitude with the exact analog curve.
#include "../src/dsp/Design.h"
#include "../src/dsp/Convolver.h"
#include <cstdio>
#include <cmath>
#include <complex>

using namespace qeq;

struct Err { double maxAudio; double maxBelow20; };

static Err measure (const NetCurve& net, const DesignResult& d, double infra)
{
    const size_t N = 1 << 20;
    std::vector<double> x (N, 0.0);
    for (size_t i = 0; i < d.ir.size() && i < N; ++i) x[i] = d.ir[i];
    std::vector<std::complex<double>> X (N / 2 + 1);
    pocketfft::r2c ({ N }, { sizeof (double) }, { sizeof (std::complex<double>) }, 0, true, x.data(), X.data(), 1.0);
    Err e { 0, 0 };
    const double fs = d.sampleRate;
    const double top = std::min (20000.0, 0.45 * fs);
    for (size_t k = 1; k < N / 2; ++k)
    {
        const double hz = (double) k * fs / (double) N;
        if (hz > top) break;
        if (hz < 10.0) continue;
        const double got = 20.0 * std::log10 (std::abs (X[k]) + 1e-300);
        const double want = 20.0 * std::log10 (idealMagnitude (net, hz) + 1e-300);
        const double err = std::abs (got - want);
        if (hz >= 20.0) e.maxAudio = std::max (e.maxAudio, err);
        else e.maxBelow20 = std::max (e.maxBelow20, err);
    }
    (void) infra;
    return e;
}

int main()
{
    const auto& lib = curveLibrary();
    const double rates[] = { 44100, 48000, 96000, 192000 };
    const double infra = 6.0;
    double worst = 0;
    std::printf ("%-40s %7s %8s %8s %10s %10s\n", "curve (decode from Flat)", "fs", "taps", "tail dB", "err 20-20k", "err 10-20");
    for (int c = 0; c < (int) lib.size() - 1; ++c)
    {
        for (double fs : rates)
        {
            for (int dir = 0; dir < 2; ++dir)
            {
                const NetCurve net = dir == 0 ? makeNet (lib[0], lib[(size_t) c]) : makeNet (lib[(size_t) c], lib[0]);
                const auto d = designMinimumPhase (net, fs, infra);
                const auto e = measure (net, d, infra);
                worst = std::max (worst, e.maxAudio);
                if (e.maxAudio > 0.001 || (fs == 48000 && c % 6 == 0))
                    std::printf ("%-36s %s %7.0f %8zu %8.1f %10.5f %10.4f\n", lib[(size_t) c].name.c_str(), dir == 0 ? "dec" : "enc",
                                 fs, d.ir.size(), d.tailDb, e.maxAudio, e.maxBelow20);
            }
        }
    }
    std::printf ("\nWORST error 20 Hz-20 kHz over all curves/rates/directions: %.6f dB\n", worst);

    // CD de-emphasis spot values at 44.1 kHz
    {
        const auto net = makeNet (lib[0], lib[1]);
        for (double hz : { 1000.0, 3183.1, 5000.0, 10000.0, 16000.0, 20000.0 })
            std::printf ("CD de-emph %7.1f Hz: %+.3f dB\n", hz, 20 * std::log10 (idealMagnitude (net, hz)));
    }

    // Convolver impulse test
    {
        const auto net = makeNet (lib[0], lib[5]); // RIAA decode
        const auto d = designMinimumPhase (net, 48000, infra);
        PartitionedConvolver conv (d.ir, blockSizeForRate (48000), 2);
        const int L = (int) d.ir.size() + 4096;
        std::vector<float> a ((size_t) L, 0.0f), b ((size_t) L, 0.0f);
        a[0] = 1.0f; b[0] = -0.5f;
        float* chans[2] = { a.data(), b.data() };
        int done = 0;
        while (done < L) { int m = std::min (173, L - done); float* p[2] = { chans[0] + done, chans[1] + done }; conv.process (p, 2, m); done += m; }
        double maxDiff = 0;
        const int lat = conv.getLatency();
        for (size_t i = 0; i < d.ir.size(); ++i)
        {
            maxDiff = std::max (maxDiff, (double) std::abs (a[i + (size_t) lat] - d.ir[i]));
            maxDiff = std::max (maxDiff, (double) std::abs (b[i + (size_t) lat] + 0.5f * d.ir[i]));
        }
        for (int i = 0; i < lat; ++i) maxDiff = std::max (maxDiff, (double) std::abs (a[(size_t) i]));
        std::printf ("Convolver impulse test (latency %d): max abs diff vs IR = %.3g\n", lat, maxDiff);
        if (maxDiff > 1e-5) { std::printf ("FAIL: convolver\n"); return 1; }
    }
    if (worst > 0.001) { std::printf ("FAIL: accuracy above 0.001 dB\n"); return 1; }
    std::printf ("PASS\n");
    return 0;
}
