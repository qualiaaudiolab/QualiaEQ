// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "Analyser.h"

namespace qeq::ui
{
void SpectrumChannel::configure (int newOrder)
{
    if (newOrder == order && fft != nullptr) return;
    order = newOrder;
    size = 1 << order;
    fft = std::make_unique<juce::dsp::FFT> (order);
    history.assign ((size_t) size, 0.0f);
    window.resize ((size_t) size);
    // 4-term Blackman-Harris
    double sum = 0.0;
    for (int i = 0; i < size; ++i)
    {
        const double x = 2.0 * juce::MathConstants<double>::pi * i / (size - 1);
        const double w = 0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x);
        window[(size_t) i] = (float) w;
        sum += w;
    }
    windowGainSq = (sum * 0.5) * (sum * 0.5); // full-scale sine -> 0 dBFS
    fftData.assign ((size_t) size * 2, 0.0f);
    power.assign ((size_t) size / 2 + 1, 0.0f);
    db.assign ((size_t) size / 2 + 1, -200.0f);
    scratch.assign (1 << 16, 0.0f);
    writePos = filled = sinceLast = 0;
}

void SpectrumChannel::clear()
{
    std::fill (power.begin(), power.end(), 0.0f);
    std::fill (db.begin(), db.end(), -200.0f);
}

bool SpectrumChannel::update (LockFreeFifo& fifo, const AnalyserSettings& s, double fs)
{
    configure (s.order);
    int got;
    while ((got = fifo.pull (scratch.data(), (int) scratch.size())) > 0)
    {
        for (int i = 0; i < got; ++i)
        {
            history[(size_t) writePos] = scratch[(size_t) i];
            if (++writePos == size) writePos = 0;
        }
        filled = std::min (size, filled + got);
        sinceLast += got;
    }
    if (s.freeze || filled < size || sinceLast < size / 4) return false;
    sinceLast = 0;

    for (int i = 0; i < size; ++i)
        fftData[(size_t) i] = history[(size_t) ((writePos + i) % size)] * window[(size_t) i];
    std::fill (fftData.begin() + size, fftData.end(), 0.0f);
    fft->performFrequencyOnlyForwardTransform (fftData.data(), true);

    const float alpha = s.speed == 0 ? 0.55f : (s.speed == 1 ? 0.82f : 0.94f);
    const int bins = size / 2 + 1;
    for (int k = 0; k < bins; ++k)
    {
        const float mag = fftData[(size_t) k];
        const float p = (float) ((double) mag * mag / windowGainSq);
        power[(size_t) k] = power[(size_t) k] * alpha + p * (1.0f - alpha);
        const double hz = std::max (1.0, (double) k * fs / size);
        const double tilt = s.tilt * std::log2 (hz / 1000.0);
        db[(size_t) k] = (float) (10.0 * std::log10 (power[(size_t) k] + 1e-20) + tilt);
    }
    return true;
}
}
