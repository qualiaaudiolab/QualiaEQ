// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - FFT analyser (runs on the message thread)
#pragma once
#include <JuceHeader.h>
#include "../PluginProcessor.h"

namespace qeq::ui
{
struct AnalyserSettings
{
    bool enabled = true;
    int show = 2;        // 0 input, 1 output, 2 both
    int order = 13;      // FFT size = 2^order
    int speed = 1;       // 0 fast, 1 medium, 2 slow
    float tilt = 4.5f;   // dB/oct around 1 kHz
    float range = 90.0f; // dB shown below 0 dBFS
    bool freeze = false;
};

class SpectrumChannel
{
public:
    void configure (int order);
    // pulls new samples, returns true if a new frame was computed
    bool update (LockFreeFifo& fifo, const AnalyserSettings& s, double sampleRate);
    const std::vector<float>& dbPerBin() const { return db; }
    int fftSize() const { return size; }
    void clear();

private:
    std::unique_ptr<juce::dsp::FFT> fft;
    int size = 0, order = 0;
    std::vector<float> history, window, fftData, power, db, scratch;
    int writePos = 0, filled = 0, sinceLast = 0;
    double windowGainSq = 1.0;
};
}
