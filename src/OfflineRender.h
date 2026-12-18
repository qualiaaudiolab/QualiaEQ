// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - offline file processing (standalone app)
#pragma once
#include <JuceHeader.h>
#include "dsp/Design.h"
#include "PluginProcessor.h"

namespace qeq
{
struct RenderSettings
{
    Curve applied, wanted;
    double infrasonicHz = 6.0;
    float gainDb = 0.0f;
    ChannelMode mode = ChannelMode::Stereo;
    bool writeCodingHistory = true; // append the processing to the BWF coding history
};

enum class OutFormat { SameAsSource = 0, Int16, Int24, Float32 };

struct NamingOptions
{
    bool suffix = true;            // false = prefix
    juce::String text { "QEQ" };   // free text, may be empty
    bool addCurves = true;         // dec-<curve> / enc-<curve> / <a>-to-<w>
    bool addExtras = true;         // channel mode (if not stereo) and gain (if not 0 dB)
};

// "dec-CDemph5015", "enc-RIAA", "RIAA-to-Columbia78", "none"
juce::String operationTag (const RenderSettings&);
// Human-readable operation, e.g. "De-emphasis (CD / DAT emphasis 50/15 us)"
juce::String operationDescription (const RenderSettings&);
juce::String sanitiseForFilename (const juce::String&);
// Output name (without folder) for a source file; always .wav
juce::String buildOutputName (const juce::File& source, const NamingOptions&, const RenderSettings&);
// Unique file in folder (adds _2, _3 ... if needed)
juce::File uniqueOutputFile (const juce::File& folder, const juce::String& name);

struct SourceInfo
{
    bool ok = false;
    juce::String error, formatName;
    double sampleRate = 0;
    int bits = 0;
    bool isFloat = false;
    int channels = 0;
    juce::int64 lengthSamples = 0;
};
SourceInfo probeFile (juce::AudioFormatManager&, const juce::File&);

class OfflineRenderer : public juce::Thread
{
public:
    OfflineRenderer (juce::File in, juce::File out, RenderSettings, OutFormat);
    ~OfflineRenderer() override { stopThread (10000); }

    void run() override;

    std::atomic<double> progress { 0.0 };
    std::atomic<bool> finished { false };

    // valid once finished == true
    bool ok = false;
    juce::String message;
    juce::int64 clippedSamples = 0;
    double peakDb = -200.0;
    double elapsedSeconds = 0.0;
    int outBits = 0;
    bool outFloat = false;

    const juce::File inputFile, outputFile;

private:
    RenderSettings settings;
    OutFormat format;
};
}
