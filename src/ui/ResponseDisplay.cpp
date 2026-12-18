// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "ResponseDisplay.h"

namespace qeq::ui
{
namespace
{
    juce::String hzText (double hz)
    {
        if (hz >= 1000.0)
            return juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz";
        if (hz >= 100.0) return juce::String (juce::roundToInt (hz)) + " Hz";
        return juce::String (hz, hz < 10.0 ? 2 : 1) + " Hz";
    }

    juce::String usText (double tau)
    {
        const double us = tau * 1e6;
        if (us >= 1000.0) return juce::String (juce::roundToInt (us)) + juce::String::fromUTF8 (" \xc2\xb5s");
        if (us >= 100.0) return juce::String (us, 1) + juce::String::fromUTF8 (" \xc2\xb5s");
        return juce::String (us, 2) + juce::String::fromUTF8 (" \xc2\xb5s");
    }
}

void ResponseDisplay::resized()
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const float errH = juce::jlimit (48.0f, 84.0f, r.getHeight() * 0.18f);
    auto main = r.removeFromTop (r.getHeight() - errH - 22.0f);
    r.removeFromTop (22.0f);
    plot = main.withTrimmedLeft (44.0f).withTrimmedRight (40.0f).withTrimmedTop (30.0f).withTrimmedBottom (20.0f);
    errPlot = r.withTrimmedLeft (44.0f).withTrimmedRight (40.0f).withTrimmedBottom (4.0f);
}

double ResponseDisplay::displayRangeDb() const
{
    if (! snap) return 12.0;
    double m = 0.0;
    for (size_t i = 0; i < snap->gridHz.size(); ++i)
        if (snap->gridHz[i] >= 10.0f)
            m = std::max (m, (double) std::abs (snap->realisedDb[i]));
    for (double r : { 3.0, 6.0, 12.0, 18.0, 24.0, 36.0, 48.0, 60.0, 72.0 })
        if (m + 1.0 <= r) return r;
    return 96.0;
}

float ResponseDisplay::xForHz (double hz) const
{
    const double t = std::log (hz / fMin) / std::log (fMax / fMin);
    return plot.getX() + (float) t * plot.getWidth();
}

double ResponseDisplay::hzForX (float x) const
{
    const double t = (x - plot.getX()) / plot.getWidth();
    return fMin * std::pow (fMax / fMin, t);
}

float ResponseDisplay::yForDb (double db) const
{
    return plot.getCentreY() - (float) (db / range) * plot.getHeight() * 0.5f;
}

bool ResponseDisplay::pollAnalyser (QualiaEQProcessor& p)
{
    analyserRate = p.getCurrentSampleRate();
    if (! an.enabled) return false;
    bool a = chIn.update (p.analyserIn, an, analyserRate);
    bool b = chOut.update (p.analyserOut, an, analyserRate);
    return a || b;
}

void ResponseDisplay::drawAnalyser (juce::Graphics& g, const SpectrumChannel& ch, bool filled, juce::Colour col)
{
    const auto& db = ch.dbPerBin();
    if (db.empty() || ch.fftSize() == 0) return;
    const double binHz = analyserRate / ch.fftSize();
    const float top = plot.getY(), bottom = plot.getBottom();
    auto yFor = [&] (float d) { return juce::jmap (juce::jlimit (-an.range, 6.0f, d), -an.range, 6.0f, bottom, top); };

    juce::Path p;
    bool started = false;
    const int W = (int) plot.getWidth();
    for (int px = 0; px <= W; px += 2)
    {
        const double f0 = hzForX (plot.getX() + (float) px), f1 = hzForX (plot.getX() + (float) px + 2.0f);
        const double b0 = f0 / binHz, b1 = f1 / binHz;
        float v;
        if (b1 - b0 < 1.0)
        {
            const int k = (int) b0;
            const float t = (float) (b0 - k);
            if (k + 2 >= (int) db.size()) break;
            const float p0 = db[(size_t) std::max (0, k - 1)], p1 = db[(size_t) k], p2 = db[(size_t) k + 1], p3 = db[(size_t) k + 2];
            v = 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t
                        + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t * t * t);
        }
        else
        {
            v = -300.0f;
            for (int k = (int) b0; k <= (int) b1 && k < (int) db.size(); ++k) v = std::max (v, db[(size_t) k]);
        }
        const float x = plot.getX() + (float) px, y = yFor (v);
        if (! started) { p.startNewSubPath (x, y); started = true; }
        else p.lineTo (x, y);
    }
    if (! started) return;
    if (filled)
    {
        juce::Path f (p);
        f.lineTo (plot.getRight(), bottom);
        f.lineTo (plot.getX(), bottom);
        f.closeSubPath();
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.55f), 0, top, col.withAlpha (0.08f), 0, bottom, false));
        g.fillPath (f);
        g.setColour (col.withAlpha (0.9f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
    else
    {
        g.setColour (col.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
}

void ResponseDisplay::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();

    g.setColour (P.graphBg);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);

    if (! snap) return;
    fMax = snap->sampleRate * 0.5;
    range = displayRangeDb();

    // out-of-audio-band shading
    g.setColour (P.grid.withAlpha (0.45f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), plot.getY(), xForHz (20.0), plot.getBottom()));
    if (fMax > 20000.0)
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xForHz (20000.0), plot.getY(), plot.getRight(), plot.getBottom()));

    // grid
    g.setFont (F.regular (11.0f));
    for (double f : { 10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 100.0, 200.0, 300.0, 400.0, 500.0, 600.0, 700.0, 800.0, 900.0,
                      1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6000.0, 7000.0, 8000.0, 9000.0, 10000.0, 20000.0, 30000.0, 40000.0,
                      50000.0, 60000.0, 70000.0, 80000.0, 90000.0, 100000.0, 200000.0 })
    {
        if (f > fMax) break;
        const bool major = f == 10 || f == 100 || f == 1000 || f == 10000 || f == 100000;
        const bool label = major || f == 20 || f == 50 || f == 200 || f == 500 || f == 2000 || f == 5000 || f == 20000 || f == 50000;
        const float x = xForHz (f);
        g.setColour (major ? P.gridStrong : P.grid);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.drawVerticalLine ((int) x, errPlot.getY(), errPlot.getBottom());
        if (label)
        {
            g.setColour (P.textDim);
            const auto t = f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f);
            g.drawText (t, juce::Rectangle<float> (x - 20, plot.getBottom() + 3, 40, 14), juce::Justification::centred);
        }
    }
    const double step = range <= 6 ? 1.0 : (range <= 12 ? 3.0 : (range <= 24 ? 6.0 : (range <= 48 ? 12.0 : 24.0)));
    for (double d = -range; d <= range + 1e-9; d += step)
    {
        const float y = yForDb (d);
        g.setColour (std::abs (d) < 1e-9 ? P.gridStrong : P.grid);
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (P.textDim);
        g.drawText ((d > 0 ? "+" : "") + juce::String ((int) d), juce::Rectangle<float> (plot.getX() - 42, y - 7, 36, 14), juce::Justification::centredRight);
    }

    // analyser (behind curves)
    if (an.enabled)
    {
        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        if (an.show != 1) drawAnalyser (g, chIn, an.show == 0, P.analyserIn);
        if (an.show != 0) drawAnalyser (g, chOut, true, P.analyserOut);
        g.restoreState();
        g.setColour (P.textDim.withAlpha (0.8f));
        g.setFont (F.regular (10.0f));
        for (float d = 0.0f; d >= -an.range; d -= (an.range > 90 ? 30.0f : 20.0f))
        {
            const float y = juce::jmap (d, -an.range, 6.0f, plot.getBottom(), plot.getY());
            g.drawText (juce::String ((int) d), juce::Rectangle<float> (plot.getRight() + 4, y - 6, 34, 12), juce::Justification::centredLeft);
        }
        g.drawText ("dBFS", juce::Rectangle<float> (plot.getRight() + 4, plot.getY() - 18, 34, 12), juce::Justification::centredLeft);
    }

    g.setColour (P.textDim);
    g.setFont (F.regular (10.0f));
    g.drawText ("dB", juce::Rectangle<float> (plot.getX() - 42, plot.getY() - 18, 36, 12), juce::Justification::centredRight);

    // corner markers
    {
        int row = 0;
        float lastX = -1000.0f;
        std::vector<std::pair<double, juce::String>> marks;
        for (auto& f : snap->net.factors)
            marks.push_back ({ tauToHz (f.tau), usText (f.tau) + juce::String::fromUTF8 (" \xc2\xb7 ") + hzText (tauToHz (f.tau)) });
        std::sort (marks.begin(), marks.end());
        g.setFont (F.semibold (10.5f));
        for (auto& [hz, label] : marks)
        {
            if (hz < fMin || hz > fMax) continue;
            const float x = xForHz (hz);
            if (x - lastX < 120.0f) row = 1 - row; else row = 0;
            lastX = x;
            float dashes[] = { 3.0f, 3.0f };
            g.setColour (P.accent.withAlpha (0.45f));
            g.drawDashedLine (juce::Line<float> (x, plot.getY() - 4.0f + row * 14.0f, x, plot.getBottom()), dashes, 2, 1.0f);
            const float tw = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 10.0f;
            auto pill = juce::Rectangle<float> (x - tw * 0.5f, plot.getY() - 27.0f + row * 14.0f, tw, 13.0f);
            pill = pill.withX (juce::jlimit (plot.getX(), plot.getRight() - tw, pill.getX()));
            g.setColour (P.graphBg);
            g.fillRoundedRectangle (pill, 3.0f);
            g.setColour (P.accent.withAlpha (0.7f));
            g.drawRoundedRectangle (pill, 3.0f, 1.0f);
            g.setColour (P.accentText);
            g.drawText (label, pill, juce::Justification::centred);
        }
        if (snap->net.needsInfrasonicLimit && snap->infrasonicHz >= fMin)
        {
            const float x = xForHz (snap->infrasonicHz);
            g.setColour (P.error.withAlpha (0.6f));
            float dashes[] = { 2.0f, 3.0f };
            g.drawDashedLine (juce::Line<float> (x, plot.getY(), x, plot.getBottom()), dashes, 2, 1.0f);
            g.setFont (F.regular (10.0f));
            g.drawText ("limit", juce::Rectangle<float> (x + 3, plot.getBottom() - 15, 40, 12), juce::Justification::centredLeft);
        }
    }

    // curves
    {
        g.saveState();
        g.reduceClipRegion (plot.expanded (0, 2).toNearestInt());
        juce::Path ideal, real;
        bool si = false, sr = false;
        for (size_t i = 0; i < snap->gridHz.size(); ++i)
        {
            const double hz = snap->gridHz[i];
            if (hz < fMin) continue;
            const float x = xForHz (hz);
            const float yi = yForDb (juce::jlimit (-range * 1.2, range * 1.2, (double) snap->idealDb[i]));
            const float yr = yForDb (juce::jlimit (-range * 1.2, range * 1.2, (double) snap->realisedDb[i]));
            if (! si) { ideal.startNewSubPath (x, yi); si = true; } else ideal.lineTo (x, yi);
            if (! sr) { real.startNewSubPath (x, yr); sr = true; } else real.lineTo (x, yr);
        }
        // fill between curve and 0 dB
        juce::Path fill (real);
        fill.lineTo (plot.getRight(), yForDb (0));
        fill.lineTo (plot.getX(), yForDb (0));
        fill.closeSubPath();
        g.setColour (P.accent.withAlpha (0.10f));
        g.fillPath (fill);

        g.setColour (P.accent.withAlpha (0.18f));
        g.strokePath (real, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (P.accent);
        g.strokePath (real, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path dashed;
        float dl[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.1f).createDashedStroke (dashed, ideal, dl, 2);
        g.setColour (P.curveIdeal.withAlpha (0.85f));
        g.fillPath (dashed);
        g.restoreState();
    }

    // legend
    {
        g.setFont (F.regular (11.0f));
        auto lg = juce::Rectangle<float> (plot.getRight() - 236, plot.getBottom() - 22, 230, 16);
        g.setColour (P.accent);
        g.fillRect (lg.getX(), lg.getCentreY() - 1.2f, 16.0f, 2.4f);
        g.setColour (P.textDim);
        g.drawText ("realised FIR", lg.withTrimmedLeft (20).withWidth (80), juce::Justification::centredLeft);
        g.setColour (P.curveIdeal.withAlpha (0.85f));
        for (int i = 0; i < 3; ++i) g.fillRect (lg.getX() + 104 + i * 6.0f, lg.getCentreY() - 0.6f, 4.0f, 1.2f);
        g.setColour (P.textDim);
        g.drawText ("exact analog", lg.withTrimmedLeft (126), juce::Justification::centredLeft);
    }

    drawErrorStrip (g);

    if (bypassed)
    {
        g.setColour (P.graphBg.withAlpha (0.55f));
        g.fillRect (plot);
        auto tag = juce::Rectangle<float> (0, 0, 120, 26).withCentre (plot.getCentre());
        g.setColour (P.warn);
        g.fillRoundedRectangle (tag, 4.0f);
        g.setColour (juce::Colours::white);
        g.setFont (F.semibold (13.0f));
        g.drawText ("BYPASSED", tag, juce::Justification::centred);
    }

    // hover readout
    if (hover && plot.contains (*hover))
    {
        const double hz = hzForX (hover->x);
        const double tau = hzToTau (hz);
        double db = 0.0;
        for (size_t i = 1; i < snap->gridHz.size(); ++i)
            if (snap->gridHz[i] >= hz)
            {
                const double t = (hz - snap->gridHz[i - 1]) / (snap->gridHz[i] - snap->gridHz[i - 1]);
                db = snap->realisedDb[i - 1] + t * (snap->realisedDb[i] - snap->realisedDb[i - 1]);
                break;
            }
        g.setColour (P.text.withAlpha (0.35f));
        g.drawVerticalLine ((int) hover->x, plot.getY(), plot.getBottom());
        const float y = yForDb (juce::jlimit (-range, range, db));
        g.setColour (P.accent);
        g.fillEllipse (hover->x - 4, y - 4, 8, 8);

        const juce::String l1 = hzText (hz) + juce::String::fromUTF8 ("  \xe2\x86\x94  \xcf\x84 = ") + usText (tau);
        const juce::String l2 = (db >= 0 ? "+" : "") + juce::String (db, 3) + " dB";
        g.setFont (F.semibold (12.0f));
        const float w = (float) std::max (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), l1),
                                          juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), l2)) + 18.0f;
        auto box = juce::Rectangle<float> (hover->x + 12, plot.getY() + 8, w, 38);
        if (box.getRight() > plot.getRight()) box.setX (hover->x - 12 - w);
        g.setColour (P.panel.withAlpha (0.95f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (P.accent.withAlpha (0.6f));
        g.drawRoundedRectangle (box, 4.0f, 1.0f);
        g.setColour (P.text);
        g.drawText (l1, box.reduced (9, 3).removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (P.accentText);
        g.drawText (l2, box.reduced (9, 3).removeFromBottom (16), juce::Justification::centredLeft);
    }
}

void ResponseDisplay::drawErrorStrip (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    g.setColour (P.grid);
    g.drawRect (errPlot);

    double maxAbs = 0.0;
    for (size_t i = 0; i < snap->gridHz.size(); ++i)
    {
        const double hz = snap->gridHz[i];
        if (hz < 20.0 || hz > std::min (20000.0, 0.45 * snap->sampleRate)) continue;
        maxAbs = std::max (maxAbs, (double) std::abs (snap->realisedDb[i] - snap->idealDb[i]));
    }
    double er = 0.001;
    for (double c : { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0 })
        if (maxAbs <= c * 0.95) { er = c; break; }

    auto yE = [&] (double e) { return errPlot.getCentreY() - (float) (juce::jlimit (-er, er, e) / er) * errPlot.getHeight() * 0.45f; };
    g.setColour (P.gridStrong);
    g.drawHorizontalLine ((int) errPlot.getCentreY(), errPlot.getX(), errPlot.getRight());

    // infrasonic-limit region (intentional deviation)
    if (snap->net.needsInfrasonicLimit)
    {
        g.setColour (P.error.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (errPlot.getX(), errPlot.getY(), xForHz (20.0), errPlot.getBottom()));
    }

    juce::Path p;
    bool st = false;
    for (size_t i = 0; i < snap->gridHz.size(); ++i)
    {
        const double hz = snap->gridHz[i];
        if (hz < fMin) continue;
        const float x = xForHz (hz), y = yE (snap->realisedDb[i] - snap->idealDb[i]);
        if (! st) { p.startNewSubPath (x, y); st = true; } else p.lineTo (x, y);
    }
    g.saveState();
    g.reduceClipRegion (errPlot.toNearestInt());
    g.setColour (P.error);
    g.strokePath (p, juce::PathStrokeType (1.3f));
    g.restoreState();

    g.setFont (F.regular (10.0f));
    g.setColour (P.textDim);
    g.drawText (juce::String::fromUTF8 ("\xc2\xb1") + juce::String (er, er < 0.01 ? 3 : 2), juce::Rectangle<float> (errPlot.getX() - 44, errPlot.getY(), 40, 12), juce::Justification::centredRight);
    g.drawText ("dB", juce::Rectangle<float> (errPlot.getX() - 44, errPlot.getBottom() - 12, 40, 12), juce::Justification::centredRight);

    g.setFont (F.semibold (10.5f));
    g.setColour (P.textDim);
    g.drawText ("ERROR  realised FIR vs exact analog curve", juce::Rectangle<float> (errPlot.getX(), errPlot.getY() - 17, 300, 14), juce::Justification::centredLeft);
    g.setColour (snap->maxErrAudioDb < 0.01 ? P.accentText : P.error);
    g.drawText ("max |error| 20 Hz - 20 kHz: " + juce::String (snap->maxErrAudioDb, 4) + " dB",
                juce::Rectangle<float> (errPlot.getRight() - 320, errPlot.getY() - 17, 320, 14), juce::Justification::centredRight);
}

void ResponseDisplay::mouseMove (const juce::MouseEvent& e)
{
    hover = e.position;
    repaint();
}

void ResponseDisplay::mouseExit (const juce::MouseEvent&)
{
    hover.reset();
    repaint();
}
}
