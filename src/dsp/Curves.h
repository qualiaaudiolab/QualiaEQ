// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - time-constant curve definitions
// Every curve is described as a PLAYBACK equalisation, i.e. what a correctly
// set-up reproducer applies to the signal coming off the medium.
// A curve is a product of first-order factors, each defined by one time constant.
#pragma once
#include <string>
#include <vector>
#include <cmath>

#ifndef QEQ_PI
#define QEQ_PI 3.14159265358979323846
#endif

namespace qeq
{
    enum class FactorType
    {
        Zero,        // (1 + sT)          : +6 dB/oct rise begins at f = 1/(2 pi T)
        Pole,        // 1 / (1 + sT)      : -6 dB/oct fall begins at f
        BassNoShelf, // (1 + sT) / (sT)   : bass rise below f that never levels off ("N" curves)
        BassCut      // sT / (1 + sT)     : bass cut below f (6 dB/oct to DC)
    };

    struct Factor
    {
        FactorType type;
        double tau; // seconds
    };

    enum class RefMode
    {
        None,   // curve is unity at DC (emphasis-type curves)
        At1kHz  // curve is normalised to 0 dB at 1 kHz (phono / tape convention)
    };

    struct Curve
    {
        std::string group;
        std::string name;
        std::vector<Factor> factors;
        RefMode ref = RefMode::None;
        std::string note;
        std::string tag; // short filename-safe identifier
    };

    inline double tauToHz (double tauSeconds) { return 1.0 / (2.0 * QEQ_PI * tauSeconds); }
    inline double hzToTau (double hz)         { return 1.0 / (2.0 * QEQ_PI * hz); }

    // Index of the "Custom" entry (always last).
    const std::vector<Curve>& curveLibrary();
    int customCurveIndex();

    std::string factorTypeName (FactorType t);

    // Filename-safe tag; for the custom curve, built from its sections (e.g. "Custom-R15-F50").
    std::string curveTag (const Curve& c);
}
