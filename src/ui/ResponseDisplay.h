// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - frequency response display with analyser, corner markers and error trace
#pragma once
#include <JuceHeader.h>
#include "Theme.h"
#include "Analyser.h"
#include <optional>

namespace qeq::ui
{
class ResponseDisplay : public juce::Component
{
public:
    explicit ResponseDisplay (QualiaLookAndFeel& lnf) : laf (lnf) {}

    void setSnapshot (std::shared_ptr<const DesignSnapshot> s) { snap = std::move (s); repaint(); }
    void setAnalyser (const AnalyserSettings& s) { an = s; }
    void setBypassed (bool b) { if (b != bypassed) { bypassed = b; repaint(); } }
    const AnalyserSettings& analyserSettings() const { return an; }
    // pulls analyser data from the processor's FIFOs; returns true if something changed
    bool pollAnalyser (QualiaEQProcessor& p);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    float xForHz (double hz) const;
    double hzForX (float x) const;
    float yForDb (double db) const;
    void drawAnalyser (juce::Graphics&, const SpectrumChannel&, bool filled, juce::Colour);
    void drawErrorStrip (juce::Graphics&);
    double displayRangeDb() const;

    QualiaLookAndFeel& laf;
    std::shared_ptr<const DesignSnapshot> snap;
    AnalyserSettings an;
    SpectrumChannel chIn, chOut;
    double analyserRate = 48000.0;

    juce::Rectangle<float> plot, errPlot;
    double fMin = 10.0, fMax = 24000.0, range = 12.0;
    std::optional<juce::Point<float>> hover;
    bool bypassed = false;
};
}
