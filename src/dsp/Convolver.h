// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - uniformly partitioned overlap-save convolver.
// Latency = block size B. All heavy setup (IR spectra) is done in the constructor,
// which is meant to run off the audio thread.
#pragma once
#include "../../third_party/pocketfft/pocketfft_hdronly.h"
#include <vector>
#include <memory>
#include <algorithm>
#include <cstring>

namespace qeq
{
class PartitionedConvolver
{
public:
    PartitionedConvolver (const std::vector<float>& ir, int blockSize, int numChannels)
        : B (blockSize), N2 (2 * blockSize), plan (std::make_unique<pocketfft::detail::pocketfft_r<float>> ((size_t) (2 * blockSize)))
    {
        K = std::max<int> (1, (int) ((ir.size() + (size_t) B - 1) / (size_t) B));
        spectra.assign ((size_t) K * (size_t) N2, 0.0f);
        std::vector<float> tmp ((size_t) N2);
        for (int k = 0; k < K; ++k)
        {
            std::fill (tmp.begin(), tmp.end(), 0.0f);
            for (int i = 0; i < B; ++i)
            {
                const size_t src = (size_t) k * (size_t) B + (size_t) i;
                if (src < ir.size()) tmp[(size_t) i] = ir[src];
            }
            plan->exec (tmp.data(), 1.0f, true);
            std::copy (tmp.begin(), tmp.end(), spectra.begin() + (ptrdiff_t) k * N2);
        }
        chans.resize ((size_t) numChannels);
        for (auto& c : chans)
        {
            c.frame.assign ((size_t) N2, 0.0f);
            c.fdl.assign ((size_t) K * (size_t) N2, 0.0f);
            c.acc.assign ((size_t) N2, 0.0f);
            c.out.assign ((size_t) B, 0.0f);
            c.in.assign ((size_t) B, 0.0f);
        }
        irLength = (int) ir.size();
    }

    int getLatency() const { return B; }
    int getIRLength() const { return irLength; }
    int numChannels() const { return (int) chans.size(); }

    void reset()
    {
        for (auto& c : chans)
        {
            std::fill (c.frame.begin(), c.frame.end(), 0.0f);
            std::fill (c.fdl.begin(), c.fdl.end(), 0.0f);
            std::fill (c.out.begin(), c.out.end(), 0.0f);
            std::fill (c.in.begin(), c.in.end(), 0.0f);
            c.head = 0;
        }
        pos = 0;
    }

    // Processes all channels in place. data[ch][n]
    void process (float* const* data, int nChannels, int numSamples)
    {
        nChannels = std::min (nChannels, (int) chans.size());
        int done = 0;
        while (done < numSamples)
        {
            const int m = std::min (B - pos, numSamples - done);
            for (int ch = 0; ch < nChannels; ++ch)
            {
                auto& c = chans[(size_t) ch];
                float* d = data[ch] + done;
                for (int i = 0; i < m; ++i)
                {
                    c.in[(size_t) (pos + i)] = d[i];
                    d[i] = c.out[(size_t) (pos + i)];
                }
            }
            pos += m;
            done += m;
            if (pos == B)
            {
                for (int ch = 0; ch < nChannels; ++ch)
                    runBlock (chans[(size_t) ch]);
                pos = 0;
            }
        }
    }

private:
    struct Chan
    {
        std::vector<float> frame, fdl, acc, out, in;
        int head = 0;
    };

    void runBlock (Chan& c)
    {
        // frame = [previous B input | new B input]
        std::memmove (c.frame.data(), c.frame.data() + B, sizeof (float) * (size_t) B);
        std::memcpy (c.frame.data() + B, c.in.data(), sizeof (float) * (size_t) B);

        c.head = (c.head + K - 1) % K;
        float* X = c.fdl.data() + (ptrdiff_t) c.head * N2;
        std::memcpy (X, c.frame.data(), sizeof (float) * (size_t) N2);
        plan->exec (X, 1.0f, true);

        // complex multiply-accumulate in FFTPACK halfcomplex layout:
        // [r0, r1, i1, r2, i2, ..., r(n/2)]
        std::fill (c.acc.begin(), c.acc.end(), 0.0f);
        float* Y = c.acc.data();
        for (int k = 0; k < K; ++k)
        {
            const float* x = c.fdl.data() + (ptrdiff_t) ((c.head + k) % K) * N2;
            const float* h = spectra.data() + (ptrdiff_t) k * N2;
            Y[0] += x[0] * h[0];
            Y[N2 - 1] += x[N2 - 1] * h[N2 - 1];
            for (int j = 1; j < N2 - 1; j += 2)
            {
                const float xr = x[j], xi = x[j + 1], hr = h[j], hi = h[j + 1];
                Y[j]     += xr * hr - xi * hi;
                Y[j + 1] += xr * hi + xi * hr;
            }
        }
        plan->exec (Y, 1.0f / (float) N2, false);
        std::memcpy (c.out.data(), Y + B, sizeof (float) * (size_t) B);
    }

    int B, N2, K = 1, pos = 0, irLength = 0;
    std::unique_ptr<pocketfft::detail::pocketfft_r<float>> plan;
    std::vector<float> spectra;
    std::vector<Chan> chans;
};
}
