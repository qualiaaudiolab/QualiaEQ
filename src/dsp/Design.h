// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - net curve construction and exact minimum-phase FIR design
#pragma once
#include "Curves.h"
#include <vector>

namespace qeq
{
    // Net correction: what the plugin applies = Playback(wanted) / Playback(applied).
    //   applied = playback EQ already applied to the signal (Flat if none)
    //   wanted  = playback EQ the signal should have had
    struct NetCurve
    {
        std::vector<Factor> factors; // after cancellation of identical opposite factors
        double scale = 1.0;          // linear normalisation gain
        bool needsInfrasonicLimit = false; // true if an uncancelled "bass rise, no shelf" remains
    };

    RefMode effectiveRef (const Curve& c);
    double curveMagnitudeAtRef (const Curve& c); // |P(ref)|, 1 for RefMode::None

    NetCurve makeNet (const Curve& applied, const Curve& wanted);

    // Exact analog magnitude (linear) of the net curve. Infinite gain at DC if needsInfrasonicLimit.
    double idealMagnitude (const NetCurve& n, double hz);

    // Butterworth order of the infrasonic limit (0 if none). Chosen so the result has 3 zeros at DC.
    int infrasonicOrder (const NetCurve& n);

    // Magnitude actually targeted by the FIR: ideal * infrasonic limit (only when needed).
    double targetMagnitude (const NetCurve& n, double hz, double infrasonicHz);

    struct DesignResult
    {
        std::vector<float> ir;
        double sampleRate = 0;
        double tailDb = -300;   // energy discarded by truncation, relative to total
        int fftSize = 0;
    };

    // Minimum-phase FIR whose magnitude equals targetMagnitude() from DC to Nyquist.
    // Minimum phase is what the original RC networks produce, so this is the
    // correct digital equivalent (no pre-ringing, no added delay).
    DesignResult designMinimumPhase (const NetCurve& n, double sampleRate, double infrasonicHz);

    // Partition / latency size for a given sample rate.
    // Normal: ~10.7 ms. Low latency: ~2.7 ms (4x the partitions, more CPU).
    int blockSizeForRate (double sampleRate, bool lowLatency = false);
}
