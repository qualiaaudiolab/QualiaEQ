// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
//
// Line-up tone analysis: finds steady tones, sweeps, noise and Dolby alignment signals
// at the head (or tail) of a transfer, measures them, and infers the replay equalisation
// correction that would bring the tones to their expected levels.
// Plain C++ (no JUCE) so it can be tested headlessly.
#pragma once
#include "../dsp/Design.h"
#include <memory>
#include <string>
#include <vector>

namespace qeq
{
enum class SegmentKind
{
    Tone,
    DolbyA,      // 850 Hz, 30 ms +10% pulse every 750 ms
    DolbyB,      // 400 Hz, 15 ms pulse every 500 ms
    DolbyC,      // 400 Hz, 5.5 ms pulse every 1.1 s
    DolbyCOld,   // 400 Hz, double pulse every 500 ms (before Sept. 1982)
    DolbyS,      // 400 Hz, two 15 ms pulses 100 ms apart every 500 ms
    DolbySR,     // pink noise with 20 ms gaps every 2 s
    Noise,       // other broadband noise
    Sweep        // gliding tone
};

std::string segmentKindName (SegmentKind);
bool isToneLike (SegmentKind); // steady tone or Dolby tone (has a frequency and a sine level)

struct Segment
{
    SegmentKind kind = SegmentKind::Tone;
    int channel = 0;            // 0 = L (or mono), 1 = R
    double start = 0.0;         // seconds
    double duration = 0.0;
    double frequency = 0.0;     // Hz; sweeps: start frequency
    double frequencyEnd = 0.0;  // sweeps: end frequency
    double levelDb = -200.0;    // tones: sine level in dBFS (full-scale sine = 0 dBFS); noise: RMS dBFS
    double snrDb = 0.0;         // tone vs everything else in the analysis frame
    double confidence = 0.0;    // 0..1
    double levelSpreadDb = 0.0; // p90 - p10 of the frame levels
    double frequencySpreadCents = 0.0;
    double pulsePeriodMs = 0.0; // Dolby tones / SR noise: measured repetition period
};

// Streaming analyser. Feed the audio in blocks with process(), then call finish().
// Dolby tones and SR noise are identified afterwards from the raw samples of each
// candidate segment (refineSegment), so the whole file never has to be held in memory.
class ToneAnalyzer
{
public:
    ToneAnalyzer (double sampleRate, int numChannels);
    ~ToneAnalyzer();

    void process (const float* const* data, int numSamples);
    std::vector<Segment> finish(); // sorted by start time, then channel

    static bool needsRefinement (const Segment&);
    // x: samples of segment.channel covering [segment.start, segment.start + segment.duration]
    static void refineSegment (Segment&, const float* x, int numSamples, double sampleRate);

    // L/R phase (degrees, positive = L leads) measured over [t0, t1] at frequency hz, or NaN.
    double interchannelPhase (double t0, double t1, double hz) const;

    double sampleRate() const { return fs; }
    int frameHop() const;
    int frameSize() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    double fs;
};

// One line-up event: the same tone found on one or both channels.
struct ToneEvent
{
    SegmentKind kind = SegmentKind::Tone;
    double start = 0, duration = 0, frequency = 0, frequencyEnd = 0;
    bool has[2] { false, false };
    double levelDb[2] { -200, -200 };
    double confidence = 0;
    double phaseLRDeg = 0;      // NaN when not measured
    double pulsePeriodMs = 0;
};

std::vector<ToneEvent> groupEvents (const std::vector<Segment>&, int numChannels, const ToneAnalyzer* phaseSource);

// Picks the EQ reference: the plain tone nearest 1 kHz (then 400 / 700 / 315 Hz); a Dolby
// tone only when there is nothing else. Returns -1 if there is no tone.
int pickReference (const std::vector<ToneEvent>&);

// Nearest standard test frequency within 6 %, else 0 (tape speed errors move tones a few %).
double nominalFrequency (double hz);

// ---------------------------------------------------------------- inference
struct ToneMeasurement
{
    double frequency = 0.0;
    double levelDb = 0.0;       // measured (dBFS)
    double expectedRelDb = 0.0; // "should be", dB relative to the reference tone
    double weight = 1.0;        // confidence
};

enum class CurveFamily { TapeAndCassette, Disc, EmphasisFM, All };

struct InferenceOptions
{
    CurveFamily family = CurveFamily::TapeAndCassette;
    std::string speed;          // "" = any, else "30 ips", "15 ips", "7.5 ips", "3.75 ips", "1.875 ips" or "cassette"
    int fixedApplied = -1;      // library index of the replay EQ actually used, or -1 to search it too
    double sampleRate = 48000.0;
};

struct CurveSuggestion
{
    int applied = -1, wanted = -1;    // library indices; both -1 for the custom fit
    std::vector<Factor> customFactors;// custom fit: correction as a playback-style curve (applied = Flat)
    std::string label;
    double rmsResidualDb = 0.0;
    double maxResidualDb = 0.0;
    std::vector<double> residualDb;   // per tone, after correction
    std::vector<std::string> equivalents;
    bool exactFit = false;            // as many parameters as tones: residual is zero by construction
};

struct InferenceResult
{
    std::vector<double> deviationDb;  // measured - expected, relative to the reference
    double rmsUncorrectedDb = 0.0;
    std::vector<CurveSuggestion> standards; // best first (at most 8)
    CurveSuggestion custom;
    bool customValid = false;
    std::vector<std::string> notes;
};

InferenceResult inferCorrection (const std::vector<ToneMeasurement>& tones, int ref, const InferenceOptions&);

// Extra checks on the events themselves (azimuth phase, L/R level balance).
std::vector<std::string> eventWarnings (const std::vector<ToneEvent>&, int ref);

// Correction (dB) of a net curve at hz, normalised to 0 dB at refHz.
double correctionDb (const NetCurve&, double hz, double refHz);
}
