// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "PluginEditor.h"

#ifndef QEQ_VERSION
 #define QEQ_VERSION "dev"
#endif

namespace qeq
{
namespace ui
{
// ---------------------------------------------------------------- Card
void Card::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto r = getLocalBounds().toFloat();
    g.setColour (P.panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    g.setColour (P.accent);
    g.fillRoundedRectangle (14.0f, 13.0f, 3.0f, 11.0f, 1.5f);
    g.setColour (P.textDim);
    g.setFont (Fonts::get().semibold (11.5f));
    g.drawText (title, juce::Rectangle<int> (23, 10, 240, 17), juce::Justification::centredLeft);
}

// ---------------------------------------------------------------- Meters
void MeterColumn::setMode (int m, float ref)
{
    mode = juce::jlimit (0, 2, m);
    vuRef = ref;
    holdIn = holdOut = -120.0f;
    for (int c = 0; c < 2; ++c) lvIn[c] = lvOut[c] = -120.0f;
    repaint();
}

void MeterColumn::update (QualiaEQProcessor& p)
{
    channels = juce::jlimit (1, 2, p.numChannelsActive.load());
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const double dt = lastTime > 0 ? juce::jlimit (0.001, 0.2, now - lastTime) : 1.0 / 30.0;
    lastTime = now;
    auto toDb = [] (double v) { return v > 1e-6 ? (float) (20.0 * std::log10 (v)) : -120.0f; };
    const int nIn = p.sumSqCountIn.exchange (0), nOut = p.sumSqCountOut.exchange (0);
    // RMS: 300 ms exponential integration of the mean square; VU: amplitude with a 65 ms time
    // constant (99 % in 300 ms). Both sine-referenced, so a sine reads its peak level in dBFS.
    const double kMs = 1.0 - std::exp (-dt / 0.300), kVu = 1.0 - std::exp (-dt / 0.065);
    for (int c = 0; c < 2; ++c)
    {
        const double pkIn = p.peakIn[(size_t) c].exchange (0.0f), pkOut = p.peakOut[(size_t) c].exchange (0.0f);
        const double sqIn = p.sumSqIn[(size_t) c].exchange (0.0f), sqOut = p.sumSqOut[(size_t) c].exchange (0.0f);
        const double msNewIn = nIn > 0 ? sqIn / nIn : 0.0, msNewOut = nOut > 0 ? sqOut / nOut : 0.0;
        float in, out;
        if (mode == Peak)
        {
            in = toDb (pkIn);
            out = toDb (pkOut);
            lvIn[c] = std::max (in, lvIn[c] - 1.5f);
            lvOut[c] = std::max (out, lvOut[c] - 1.5f);
        }
        else if (mode == Rms)
        {
            msIn[c] += (msNewIn - msIn[c]) * kMs;
            msOut[c] += (msNewOut - msOut[c]) * kMs;
            lvIn[c] = in = toDb (std::sqrt (2.0 * msIn[c]));
            lvOut[c] = out = toDb (std::sqrt (2.0 * msOut[c]));
        }
        else
        {
            msIn[c] += (std::sqrt (2.0 * msNewIn) - msIn[c]) * kVu;
            msOut[c] += (std::sqrt (2.0 * msNewOut) - msOut[c]) * kVu;
            lvIn[c] = in = toDb (msIn[c]);
            lvOut[c] = out = toDb (msOut[c]);
        }
        holdIn = std::max (holdIn, in);
        holdOut = std::max (holdOut, out);
    }
    repaint();
}

void MeterColumn::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    auto r = getLocalBounds().toFloat();
    g.setColour (P.panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

    auto area = r.reduced (8.0f).withTrimmedTop (24.0f).withTrimmedBottom (30.0f);
    const float bw = 8.0f, gap = 3.0f, labelGap = 26.0f;
    const float lo = scaleMin(), hi = scaleMax();
    auto yFor = [&] (float v) { return juce::jmap (juce::jlimit (lo, hi, v), lo, hi, area.getBottom(), area.getY()); };
    const float hot = mode == Vu ? 0.0f : -0.1f; // red above 0 VU / at full scale

    auto drawGroup = [&] (float x, const float* lv, float hold, const juce::String& name)
    {
        for (int c = 0; c < channels; ++c)
        {
            auto bar = juce::Rectangle<float> (x + c * (bw + gap), area.getY(), bw, area.getHeight());
            g.setColour (P.meterBg);
            g.fillRoundedRectangle (bar, 2.0f);
            const float y = yFor (reading (lv[c]));
            if (lv[c] > -119.0f)
            {
                auto fill = bar.withTop (y);
                if (mode == Vu)
                    g.setGradientFill (juce::ColourGradient (P.error, 0, yFor (0.5f), P.accent, 0, yFor (-1.0f), false));
                else
                    g.setGradientFill (juce::ColourGradient (P.warn, 0, yFor (0.0f), P.accent, 0, yFor (-12.0f), false));
                g.fillRoundedRectangle (fill, 2.0f);
            }
        }
        const float gw = channels * bw + (channels - 1) * gap;
        g.setColour (P.textDim);
        g.setFont (F.semibold (10.5f));
        g.drawText (name, juce::Rectangle<float> (x - 8, r.getY() + 6, gw + 16, 14), juce::Justification::centred);
        const float v = reading (hold);
        g.setColour (v > hot ? P.warn : P.text);
        g.setFont (F.regular (10.5f));
        g.drawText (hold <= -119.0f ? "-inf" : (v > 0.0f ? "+" : "") + juce::String (std::min (v, 99.9f), 1),
                    juce::Rectangle<float> (x - 10, area.getBottom() + 8, gw + 20, 14), juce::Justification::centred);
    };

    const float groupW = channels * bw + (channels - 1) * gap;
    const float total = groupW * 2 + labelGap;
    const float x0 = r.getCentreX() - total * 0.5f;
    drawGroup (x0, lvIn, holdIn, "IN");
    drawGroup (x0 + groupW + labelGap, lvOut, holdOut, "OUT");

    // scale between the groups
    g.setFont (F.regular (9.5f));
    std::vector<float> ticks;
    if (mode == Vu) ticks = { 3, 0, -3, -5, -7, -10, -20 };
    else            ticks = { 0, -6, -12, -18, -24, -36, -48, -60 };
    const float lx = x0 + groupW, lw = labelGap;
    for (float t : ticks)
    {
        const float y = yFor (t);
        g.setColour (mode == Vu && t > 0 ? P.error : P.textDim);
        g.drawText ((t > 0 ? "+" : "") + juce::String ((int) t), juce::Rectangle<float> (lx, y - 6.0f, lw, 12.0f), juce::Justification::centred);
    }
    g.setColour (P.textDim);
    g.setFont (F.regular (9.5f));
    const juce::String unit = mode == Vu ? juce::String ("VU ") + juce::String ((int) vuRef) : (mode == Rms ? juce::String ("RMS dBFS") : juce::String ("dBFS"));
    g.drawText (unit, juce::Rectangle<float> (r.getX(), area.getBottom() + 22, r.getWidth(), 12), juce::Justification::centred);
}

// ---------------------------------------------------------------- Net table
void NetTable::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    if (! snap) return;
    auto r = getLocalBounds();

    auto head = r.removeFromTop (20);
    g.setFont (F.semibold (10.5f));
    g.setColour (P.textDim);
    const int c0 = 0, c1 = (int) (r.getWidth() * 0.40), c2 = (int) (r.getWidth() * 0.62), c3 = (int) (r.getWidth() * 0.82);
    g.drawText ("SECTION", head.withX (c0).withWidth (c1 - c0), juce::Justification::centredLeft);
    g.drawText (juce::String::fromUTF8 ("TIME CONSTANT"), head.withX (c1).withWidth (c2 - c1), juce::Justification::centredRight);
    g.drawText ("FREQUENCY", head.withX (c2).withWidth (c3 - c2), juce::Justification::centredRight);
    g.drawText ("SLOPE", head.withX (c3).withWidth (r.getWidth() - c3), juce::Justification::centredRight);
    g.setColour (P.panelEdge);
    g.drawHorizontalLine (head.getBottom(), 0.0f, (float) getWidth());

    auto factors = snap->net.factors;
    std::sort (factors.begin(), factors.end(), [] (auto& a, auto& b) { return a.tau > b.tau; });

    const int rowH = 19;
    g.setFont (F.regular (12.5f));
    if (factors.empty())
    {
        g.setColour (P.textDim);
        g.drawText ("Flat - the selected curves cancel completely.", r.removeFromTop (rowH + 6), juce::Justification::centredLeft);
        return;
    }
    const int maxRows = std::max (1, (r.getHeight() - 20) / rowH);
    int shown = 0;
    for (auto& f : factors)
    {
        if (shown == maxRows) break;
        auto row = r.removeFromTop (rowH);
        juce::String what, slope;
        switch (f.type)
        {
            case FactorType::Zero:        what = "Rise starts";          slope = "+6 dB/oct"; break;
            case FactorType::Pole:        what = "Fall starts";          slope = "-6 dB/oct"; break;
            case FactorType::BassNoShelf: what = "Bass rise (no shelf)"; slope = "+6 below"; break;
            case FactorType::BassCut:     what = "Bass cut";             slope = "-6 below"; break;
        }
        g.setColour (P.text);
        g.drawText (what, row.withX (c0).withWidth (c1 - c0), juce::Justification::centredLeft);
        g.setColour (P.accentText);
        g.setFont (F.semibold (12.5f));
        g.drawText ((f.tau * 1e6 >= 1000 ? juce::String (juce::roundToInt (f.tau * 1e6)) : juce::String (f.tau * 1e6, 2)) + juce::String::fromUTF8 (" \xc2\xb5s"),
                    row.withX (c1).withWidth (c2 - c1), juce::Justification::centredRight);
        g.setFont (F.regular (12.5f));
        g.setColour (P.text);
        g.drawText (juce::String (tauToHz (f.tau), 1) + " Hz", row.withX (c2).withWidth (c3 - c2), juce::Justification::centredRight);
        g.setColour (P.textDim);
        g.drawText (slope, row.withX (c3).withWidth (r.getWidth() - c3), juce::Justification::centredRight);
        ++shown;
    }
    g.setColour (P.textDim);
    g.setFont (F.regular (11.0f));
    juce::String foot = juce::String::fromUTF8 ("f = 1 / (2\xcf\x80\xcf\x84)    ")
                      + juce::String::fromUTF8 ("\xc2\xb7  normalised: ")
                      + (snap->net.needsInfrasonicLimit || effectiveRef (snap->wanted) == RefMode::At1kHz
                             || effectiveRef (snap->applied) == RefMode::At1kHz ? "0 dB at 1 kHz" : "0 dB at DC");
    if ((int) factors.size() > shown) foot << "   (+" << (int) factors.size() - shown << " more)";
    g.drawText (foot, getLocalBounds().removeFromBottom (16), juce::Justification::centredLeft);
}

// ---------------------------------------------------------------- Custom editor
CustomEditor::CustomEditor (QualiaLookAndFeel& l, QualiaEQProcessor& p) : laf (l), proc (p)
{
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto& r = rows[(size_t) i];
        addAndMakeVisible (r.on);
        addAndMakeVisible (r.type);
        addAndMakeVisible (r.us);
        addAndMakeVisible (r.hz);
        r.type.addItem ("Rise", 1);
        r.type.addItem ("Fall", 2);
        r.type.addItem ("No shelf", 3);
        r.type.addItem ("Bass cut", 4);
        r.type.setTooltip ("Rise: +6 dB/oct above f (zero).  Fall: -6 dB/oct above f (pole).\n"
                           "Bass rise, no shelf: bass keeps rising below f (pre-RIAA 'N' turnover).\n"
                           "Bass cut: 6 dB/oct cut below f.");
        for (auto* t : { &r.us, &r.hz })
        {
            t->setInputRestrictions (12, "0123456789.,");
            t->setJustification (juce::Justification::centredRight);
            t->setFont (Fonts::get().regular (13.0f));
            t->setIndents (4, 3);
        }
        r.us.setTooltip (juce::String::fromUTF8 ("Time constant in \xc2\xb5s"));
        r.hz.setTooltip ("Corner frequency in Hz (= 159154.9 / time constant in us)");
        r.on.onClick = [this] { push(); };
        r.type.onChange = [this] { push(); };
        r.us.onReturnKey = [this, i] { editorChanged (i, false); };
        r.us.onFocusLost = [this, i] { editorChanged (i, false); };
        r.hz.onReturnKey = [this, i] { editorChanged (i, true); };
        r.hz.onFocusLost = [this, i] { editorChanged (i, true); };
    }
    ref.addItem ("0 dB at DC", 1);
    ref.addItem ("0 dB at 1 kHz", 2);
    ref.onChange = [this] { push(); };
    refLabel.setText ("Reference", juce::dontSendNotification);
    refLabel.setFont (Fonts::get().regular (12.0f));
    addAndMakeVisible (ref);
    addAndMakeVisible (refLabel);
    refreshFromProcessor();
}

void CustomEditor::applyPalette()
{
    for (auto& r : rows)
        for (auto* t : { &r.us, &r.hz })
        {
            t->setColour (juce::TextEditor::textColourId, laf.pal().text);
            t->applyColourToAllText (laf.pal().text, true);
        }
    refLabel.setColour (juce::Label::textColourId, laf.pal().textDim);
}

void CustomEditor::refreshFromProcessor()
{
    updating = true;
    const auto c = proc.getCustom();
    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto& r = rows[i];
        r.on.setToggleState (c.corners[i].enabled, juce::dontSendNotification);
        r.type.setSelectedId (c.corners[i].type + 1, juce::dontSendNotification);
        r.us.setText (juce::String (c.corners[i].tauUs, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."), false);
        r.hz.setText (juce::String (tauToHz (c.corners[i].tauUs * 1e-6), 2), false);
    }
    ref.setSelectedId (c.refAt1k ? 2 : 1, juce::dontSendNotification);
    updating = false;
}

void CustomEditor::editorChanged (int i, bool fromHz)
{
    auto& r = rows[(size_t) i];
    const double v = (fromHz ? r.hz : r.us).getText().replaceCharacter (',', '.').getDoubleValue();
    if (v <= 0.0) { refreshFromProcessor(); return; }
    const double us = fromHz ? hzToTau (v) * 1e6 : v;
    r.us.setText (juce::String (us, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."), false);
    r.hz.setText (juce::String (tauToHz (us * 1e-6), 2), false);
    push();
}

void CustomEditor::push()
{
    if (updating) return;
    CustomCurveData c;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto& r = rows[i];
        const double us = r.us.getText().replaceCharacter (',', '.').getDoubleValue();
        c.corners[i] = { r.on.getToggleState(), juce::jmax (0, r.type.getSelectedId() - 1), us > 0 ? us : 50.0 };
    }
    c.refAt1k = ref.getSelectedId() == 2;
    proc.setCustom (c);
}

void CustomEditor::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    g.setColour (P.textDim);
    g.setFont (Fonts::get().semibold (10.0f));
    const int colW = getWidth() / 2;
    for (int c = 0; c < 2; ++c)
    {
        const int x = c * colW;
        g.drawText ("SECTION", x + 24, 0, 100, 14, juce::Justification::centredLeft);
        g.drawText (juce::String::fromUTF8 ("\xc2\xb5s"), x + colW - 152, 0, 62, 14, juce::Justification::centredRight);
        g.drawText ("Hz", x + colW - 82, 0, 70, 14, juce::Justification::centredRight);
    }
}

void CustomEditor::resized()
{
    const int colW = getWidth() / 2;
    const int rowH = 25;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const int col = i / 4, row = i % 4;
        auto rr = juce::Rectangle<int> (col * colW, 16 + row * rowH, colW - 12, rowH - 3);
        auto& r = rows[(size_t) i];
        r.on.setBounds (rr.removeFromLeft (22));
        r.hz.setBounds (rr.removeFromRight (70));
        rr.removeFromRight (4);
        r.us.setBounds (rr.removeFromRight (62));
        rr.removeFromRight (6);
        r.type.setBounds (rr);
    }
    auto b = getLocalBounds().removeFromBottom (24);
    refLabel.setBounds (b.removeFromLeft (70));
    ref.setBounds (b.removeFromLeft (130).reduced (0, 1));
}
}

// ---------------------------------------------------------------- About
namespace ui
{
AboutOverlay::AboutOverlay (QualiaLookAndFeel& l) : laf (l)
{
    repoLink.setButtonText ("github.com/qualiaaudiolab/QualiaEQ");
    repoLink.setURL (juce::URL ("https://github.com/qualiaaudiolab/QualiaEQ"));
    repoLink.setFont (Fonts::get().semibold (13.0f), false, juce::Justification::centredLeft);
    addAndMakeVisible (repoLink);
    donateButton.getProperties().set ("accentFill", true);
    donateButton.setTooltip ("Opens the Qualia Audio Lab donation page (PayPal or card) in your browser");
    donateButton.onClick = [] { juce::URL ("https://www.paypal.com/donate/?hosted_button_id=DZY384RV497CC").launchInDefaultBrowser(); };
    addAndMakeVisible (donateButton);
    closeButton.onClick = [this] { setVisible (false); };
    addAndMakeVisible (closeButton);
    setWantsKeyboardFocus (true);
}

juce::Rectangle<float> AboutOverlay::card() const
{
    return getLocalBounds().toFloat().withSizeKeepingCentre (620.0f, 464.0f);
}

void AboutOverlay::resized()
{
    auto c = card().toNearestInt().reduced (28, 24);
    repoLink.setBounds (c.getX(), c.getY() + 104, 320, 20);
    closeButton.setBounds (c.getRight() - 90, c.getBottom() - 28, 90, 28);
    donateButton.setBounds (c.getX(), c.getBottom() - 28, 170, 28);
    repoLink.setColour (juce::HyperlinkButton::textColourId, laf.pal().accentText);
}

void AboutOverlay::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto cr = card();
    g.setColour (P.panel);
    g.fillRoundedRectangle (cr, 8.0f);
    g.setColour (P.accent.withAlpha (0.6f));
    g.drawRoundedRectangle (cr.reduced (0.5f), 8.0f, 1.0f);
    repoLink.setColour (juce::HyperlinkButton::textColourId, P.accentText);

    auto c = cr.reduced (28.0f, 24.0f);
    // logo
    const float cx = c.getX() + 22.0f, cy = c.getY() + 22.0f, s = 22.0f / 150.0f;
    g.setColour (juce::Colour (0xff36b374)); g.fillEllipse (cx - 150 * s, cy - 150 * s, 300 * s, 300 * s);
    g.setColour (juce::Colour (0xff231f20)); g.fillEllipse (cx - 90 * s, cy - 90 * s, 180 * s, 180 * s);
    g.setColour (juce::Colours::white);
    g.fillEllipse (cx - 30 * s, cy - 30 * s, 60 * s, 60 * s);
    g.fillEllipse (cx - 30 * s, cy + 60 * s, 60 * s, 60 * s);

    g.setColour (P.text);
    g.setFont (F.semibold (24.0f));
    g.drawText ("QualiaEQ", c.getX() + 56, c.getY() + 2, 300, 26, juce::Justification::centredLeft);
    g.setColour (P.textDim);
    g.setFont (F.regular (12.5f));
    g.drawText ("Version " + juce::String (QEQ_VERSION) + juce::String::fromUTF8 ("  \xc2\xb7  time-constant equaliser"),
                c.getX() + 57, c.getY() + 28, 400, 16, juce::Justification::centredLeft);

    g.setColour (P.text);
    g.setFont (F.semibold (14.0f));
    g.drawText (juce::String::fromUTF8 ("\xc2\xa9 2026 Carlos Nascimento, Qualia Audio Lab"), c.getX(), c.getY() + 70, c.getWidth(), 20, juce::Justification::centredLeft);
    g.setColour (P.textDim);
    g.setFont (F.regular (12.0f));
    g.drawText ("Source code:", c.getX(), c.getY() + 90, 200, 14, juce::Justification::centredLeft);

    juce::AttributedString t;
    t.setJustification (juce::Justification::topLeft);
    t.setLineSpacing (3.0f);
    auto add = [&] (const juce::String& txt, bool bold) { t.append (txt, bold ? F.semibold (12.5f) : F.regular (12.5f), bold ? P.text : P.textDim); };
    add ("Licence\n", true);
    add ("Free software under the GNU Affero General Public License v3, with additional attribution terms "
         "(see LICENSE and NOTICE.md). Modified versions must keep the attribution \"QualiaEQ by Carlos Nascimento, "
         "Qualia Audio Lab\" and be marked as modified. This program comes with ABSOLUTELY NO WARRANTY.\n\n", false);
    add ("Third-party\n", true);
    add (juce::String::fromUTF8 ("JUCE 8 (AGPLv3)  \xc2\xb7  pocketfft (BSD-3-Clause)  \xc2\xb7  Inter typeface (SIL OFL 1.1)  \xc2\xb7  "
         "Steinberg ASIO SDK (GPLv3, standalone app). VST is a registered trademark of Steinberg Media Technologies GmbH.\n\n"), false);
    add ("Curve data\n", true);
    add ("IASA TC-04, Audacity 78/LP equalisation tables, microgroove.jp, richardhess.com.", false);
    t.draw (g, juce::Rectangle<float> (c.getX(), c.getY() + 136, c.getWidth(), c.getHeight() - 210));

    g.setColour (P.text);
    g.setFont (F.regular (12.5f));
    g.drawText ("QualiaEQ is free. If it is useful in your work, please consider a donation.",
                juce::Rectangle<float> (c.getX(), c.getBottom() - 54, c.getWidth(), 18), juce::Justification::centredLeft);
}
}

// ================================================================ Editor
QualiaEQEditor::QualiaEQEditor (QualiaEQProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    juce::PropertiesFile::Options o;
    o.applicationName = "QualiaEQ";
    o.filenameSuffix = "settings";
    o.folderName = "Qualia Audio Lab";
    o.osxLibrarySubFolder = "Application Support";
    appProps.setStorageParameters (o);
    if (auto* s = appProps.getUserSettings())
        dark = s->getBoolValue ("darkTheme", true);

    setLookAndFeel (&laf);
    juce::LookAndFeel::setDefaultLookAndFeel (&laf);

    addAndMakeVisible (display);
    addAndMakeVisible (meters);
    meters.setTooltip ("Click to reset the hold values");
    addAndMakeVisible (meterCard);
    {
        int idx = 0;
        for (auto* b : { &meterPeak, &meterRms, &meterVu })
        {
            b->setClickingTogglesState (false);
            b->onClick = [this, idx] { setMeterMode (idx, true); };
            meterCard.addAndMakeVisible (*b);
            ++idx;
        }
        meterPeak.setTooltip ("Sample peak, dBFS");
        meterRms.setTooltip ("RMS over 300 ms, dBFS (AES17: a full-scale sine reads 0 dBFS)");
        meterVu.setTooltip ("VU ballistics (99 % in 300 ms), sine-calibrated; 0 VU at the level below");
        vuRefLabel.setText ("0 VU, dBFS", juce::dontSendNotification);
        vuRefLabel.setFont (ui::Fonts::get().regular (11.5f));
        meterCard.addAndMakeVisible (vuRefLabel);
        for (int db : { -12, -14, -16, -18, -20, -22, -24 })
            vuRefBox.addItem (juce::String (db), 100 + db);
        vuRefBox.setTooltip ("Digital level that reads 0 VU (sine)");
        vuRefBox.onChange = [this] { setMeterMode (meters.getMode(), true); };
        meterCard.addAndMakeVisible (vuRefBox);
    }
    aboutLink.setTooltip ("About QualiaEQ");
    aboutLink.onClick = [this] { about.setVisible (true); about.toFront (true); about.grabKeyboardFocus(); };
    addAndMakeVisible (aboutLink);
    addChildComponent (about);

    // channel mode segmented control
    const auto names = QualiaEQProcessor::channelModeNames();
    auto* modeParam = p.apvts.getParameter ("mode");
    for (int i = 0; i < (int) modeButtons.size(); ++i)
    {
        auto& b = modeButtons[(size_t) i];
        b.setButtonText (names[i].toUpperCase());
        b.setClickingTogglesState (false);
        int flags = 0;
        if (i > 0) flags |= juce::Button::ConnectedOnLeft;
        if (i < (int) modeButtons.size() - 1) flags |= juce::Button::ConnectedOnRight;
        b.setConnectedEdges (flags);
        b.onClick = [this, i] { if (modeAttachment) modeAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    modeButtons[0].setTooltip ("Process left and right");
    modeButtons[1].setTooltip ("Sum to mono, process, output the same signal on both channels");
    modeButtons[2].setTooltip ("Process only the Mid (L+R) component; Side passes unchanged (latency-aligned)");
    modeButtons[3].setTooltip ("Process only the Side (L-R) component; Mid passes unchanged (latency-aligned)");
    modeButtons[4].setTooltip ("Process only the left channel");
    modeButtons[5].setTooltip ("Process only the right channel");
    modeAttachment = std::make_unique<juce::ParameterAttachment> (*modeParam, [this] (float v)
    {
        for (int i = 0; i < (int) modeButtons.size(); ++i)
            modeButtons[(size_t) i].setToggleState (i == (int) v, juce::dontSendNotification);
    });
    modeAttachment->sendInitialUpdate();

    bypassButton.setClickingTogglesState (true);
    bypassButton.getProperties().set ("warn", true);
    bypassButton.setTooltip ("Bypass (latency-compensated, click-free). Also follows the host's bypass.");
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "bypass", bypassButton);
    addAndMakeVisible (bypassButton);

    latencyButton.setClickingTogglesState (false);
    latencyButton.setToggleState (p.isLowLatency(), juce::dontSendNotification);
    latencyButton.setTooltip ("Low latency: about 2.7 ms instead of 10.7 ms, at a higher CPU cost.\n"
                              "Identical filter and accuracy. Useful for monitoring / the standalone app.");
    latencyButton.onClick = [this]
    {
        proc.setLowLatency (! proc.isLowLatency());
        latencyButton.setToggleState (proc.isLowLatency(), juce::dontSendNotification);
    };
    addAndMakeVisible (latencyButton);

    analyserButton.onClick = [this] { showAnalyserMenu(); };
    themeButton.onClick = [this] { applyTheme (! dark); };
    addAndMakeVisible (analyserButton);
    addAndMakeVisible (themeButton);

    // curve card
    addAndMakeVisible (curveCard);
    appliedLabel.setText ("Signal already decoded / played back with", juce::dontSendNotification);
    wantedLabel.setText ("Correct playback curve", juce::dontSendNotification);
    for (auto* l : { &appliedLabel, &wantedLabel })
    {
        l->setFont (ui::Fonts::get().regular (12.0f));
        curveCard.addAndMakeVisible (*l);
    }
    fillCurveBox (appliedBox);
    fillCurveBox (wantedBox);
    appliedBox.setTooltip ("The equalisation already present in the signal's playback chain.\n"
                           "Flat = raw transfer (e.g. an emphasised CD rip, a flat phono preamp).");
    wantedBox.setTooltip ("The curve the source was actually recorded with.");
    curveCard.addAndMakeVisible (appliedBox);
    curveCard.addAndMakeVisible (wantedBox);
    appliedAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "applied", appliedBox);
    wantedAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "wanted", wantedBox);
    for (auto* b : { &appliedBox, &wantedBox })
        b->onChange = [this, b]
        {
            if (b->getSelectedItemIndex() == customCurveIndex()) showTab (1);
            updateSummary();
        };
    swapButton.setButtonText ("SWAP");
    swapButton.setTooltip ("Swap the two curves (decode <-> encode)");
    swapButton.onClick = [this] { swapCurves(); };
    curveCard.addAndMakeVisible (swapButton);
    summary.setFont (ui::Fonts::get().semibold (13.0f));
    infoLine.setFont (ui::Fonts::get().regular (11.5f));
    summary.setMinimumHorizontalScale (1.0f);
    summary.setJustificationType (juce::Justification::topLeft);
    curveCard.addAndMakeVisible (summary);
    curveCard.addAndMakeVisible (infoLine);

    // time constant card
    addAndMakeVisible (tcCard);
    for (auto* b : { &tabNet, &tabCustom })
    {
        b->setClickingTogglesState (false);
        tcCard.addAndMakeVisible (*b);
    }
    tabNet.setConnectedEdges (juce::Button::ConnectedOnRight);
    tabCustom.setConnectedEdges (juce::Button::ConnectedOnLeft);
    tabNet.onClick = [this] { showTab (0); };
    tabCustom.onClick = [this] { showTab (1); };
    tcCard.addAndMakeVisible (netTable);
    tcCard.addChildComponent (customEditor);

    // output card
    addAndMakeVisible (outCard);
    infraLabel.setText ("Infrasonic limit", juce::dontSendNotification);
    gainLabel.setText ("Output gain", juce::dontSendNotification);
    for (auto* l : { &infraLabel, &gainLabel })
    {
        l->setFont (ui::Fonts::get().regular (12.0f));
        outCard.addAndMakeVisible (*l);
    }
    infraNote.setFont (ui::Fonts::get().regular (11.0f));
    infraNote.setMinimumHorizontalScale (1.0f);
    infraNote.setJustificationType (juce::Justification::topLeft);
    outCard.addAndMakeVisible (infraNote);
    for (auto* s : { &infraSlider, &gainSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
        outCard.addAndMakeVisible (*s);
    }
    infraSlider.setTooltip ("Curves whose bass keeps rising to DC (no shelf) are limited below this frequency\n"
                            "by a Butterworth high-pass. The curve stays exact above about 3x this value.");
    infraAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "infra", infraSlider);
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "gain", gainSlider);
    infraSlider.setTextValueSuffix (" Hz");
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    infraSlider.setDoubleClickReturnValue (true, 6.0);

    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone || proc.forceFilePanel)
    {
        filePanel = std::make_unique<ui::FilePanel> (laf, proc, appProps.getUserSettings());
        addAndMakeVisible (*filePanel);
        tonePanel = std::make_unique<ui::TonePanel> (laf, proc, *filePanel, appProps.getUserSettings());
        addChildComponent (*tonePanel);
        filePanel->onTonesClicked = [this] { if (tonePanel->isVisible()) tonePanel->close(); else tonePanel->open(); };
        filePanel->onFileLoaded = [this] { tonePanel->fileChanged(); };
        tonePanel->onClose = [this] { grabKeyboardFocus(); };
        tonePanel->onCustomApplied = [this] { customEditor.refreshFromProcessor(); showTab (1); };
    }

    loadAnalyserSettings();
    vuRefBox.setSelectedId (100 + juce::jlimit (-24, -12, (int) proc.uiState.getProperty ("vuRef", -18)), juce::dontSendNotification);
    setMeterMode ((int) proc.uiState.getProperty ("meterMode", 0), false);
    applyTheme (dark);
    showTab (appliedBox.getSelectedItemIndex() == customCurveIndex() || wantedBox.getSelectedItemIndex() == customCurveIndex() ? 1 : 0);

    setResizable (true, true);
    const int extra = filePanel ? 262 : 0;
    // below this size text would have to shrink or be cut: the window stops there instead
    setResizeLimits (1280, 700 + extra, 8000, 5000);
    setSize (1320, 760 + extra);
    setWantsKeyboardFocus (filePanel != nullptr);
    startTimerHz (30);
}

void QualiaEQEditor::setMeterMode (int mode, bool save)
{
    mode = juce::jlimit (0, 2, mode);
    const int ref = vuRefBox.getSelectedId() > 0 ? vuRefBox.getSelectedId() - 100 : -18;
    meters.setMode (mode, (float) ref);
    meterPeak.setToggleState (mode == 0, juce::dontSendNotification);
    meterRms.setToggleState (mode == 1, juce::dontSendNotification);
    meterVu.setToggleState (mode == 2, juce::dontSendNotification);
    vuRefLabel.setEnabled (mode == 2);
    vuRefBox.setEnabled (mode == 2);
    if (save)
    {
        proc.uiState.setProperty ("meterMode", mode, nullptr);
        proc.uiState.setProperty ("vuRef", ref, nullptr);
    }
}

// Standalone: maximise button in the title bar (double-click on the title bar toggles it);
// double-click on the QualiaEQ header bar does the same.
void QualiaEQEditor::parentHierarchyChanged()
{
    if (filePanel == nullptr) return;
    if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
        if (w->getMaximiseButton() == nullptr)
            w->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, false);
}

void QualiaEQEditor::toggleFullScreen()
{
    if (auto* w = findParentComponentOfClass<juce::ResizableWindow>())
        w->setFullScreen (! w->isFullScreen());
}

void QualiaEQEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (filePanel != nullptr && e.getPosition().y < 52) toggleFullScreen();
}

QualiaEQEditor::~QualiaEQEditor()
{
    stopTimer();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void QualiaEQEditor::fillCurveBox (juce::ComboBox& box)
{
    const auto& lib = curveLibrary();
    std::string group;
    for (int i = 0; i < (int) lib.size(); ++i)
    {
        if (lib[(size_t) i].group != group)
        {
            group = lib[(size_t) i].group;
            box.addSectionHeading (group);
        }
        box.addItem (lib[(size_t) i].name, i + 1);
    }
}

void QualiaEQEditor::showTab (int t)
{
    tabNet.setToggleState (t == 0, juce::dontSendNotification);
    tabCustom.setToggleState (t == 1, juce::dontSendNotification);
    netTable.setVisible (t == 0);
    customEditor.setVisible (t == 1);
    if (t == 1) customEditor.refreshFromProcessor();
}

void QualiaEQEditor::applyTheme (bool d)
{
    dark = d;
    laf.setPalette (dark ? ui::darkPalette() : ui::lightPalette());
    themeButton.setButtonText (dark ? "LIGHT" : "DARK");
    themeButton.setTooltip (dark ? "Switch to light theme" : "Switch to dark theme");
    if (auto* s = appProps.getUserSettings())
    {
        s->setValue ("darkTheme", dark);
        s->saveIfNeeded();
    }
    const auto& P = laf.pal();
    for (auto* l : { &appliedLabel, &wantedLabel, &infraLabel, &gainLabel })
        l->setColour (juce::Label::textColourId, P.textDim);
    summary.setColour (juce::Label::textColourId, P.accentText);
    infoLine.setColour (juce::Label::textColourId, P.textDim);
    infraNote.setColour (juce::Label::textColourId, P.textDim);
    if (filePanel) filePanel->applyPalette();
    if (tonePanel) tonePanel->applyPalette();
    customEditor.applyPalette();
    sendLookAndFeelChange();
    for (auto* c : getChildren()) c->sendLookAndFeelChange();
    repaint();
}

void QualiaEQEditor::swapCurves()
{
    auto* a = proc.apvts.getParameter ("applied");
    auto* w = proc.apvts.getParameter ("wanted");
    const float va = a->getValue(), vw = w->getValue();
    a->beginChangeGesture(); a->setValueNotifyingHost (vw); a->endChangeGesture();
    w->beginChangeGesture(); w->setValueNotifyingHost (va); w->endChangeGesture();
}

void QualiaEQEditor::updateSummary()
{
    auto s = proc.getSnapshot();
    if (! s) return;
    const int ia = appliedBox.getSelectedItemIndex(), iw = wantedBox.getSelectedItemIndex();
    const juce::String A = s->applied.name, W = s->wanted.name;
    juce::String t;
    if (s->net.factors.empty() && std::abs (s->net.scale - 1.0) < 1e-9) t = "No change - the curves are identical";
    else if (ia == 0) t = (iw == 1 ? juce::String ("De-emphasis: removes CD / DAT pre-emphasis") : "Decode: applies " + W + " playback EQ");
    else if (iw == 0) t = (ia == 1 ? juce::String ("Pre-emphasis: applies CD / DAT emphasis") : "Encode: re-applies " + A + " recording EQ");
    else t = "Convert: undo " + A + ", apply " + W;
    summary.setText (t, juce::dontSendNotification);

    const double ms = 1000.0 * s->latency / s->sampleRate;
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
    infoLine.setText ("Minimum-phase FIR " + juce::String (s->taps) + " taps" + dot + "latency " + juce::String (s->latency)
                          + " smp (" + juce::String (ms, 1) + " ms)" + dot + juce::String (s->sampleRate / 1000.0, 1) + " kHz",
                      juce::dontSendNotification);

    const bool need = s->net.needsInfrasonicLimit;
    infraSlider.setEnabled (need);
    infraNote.setText (need ? "Active: this curve's bass rises without a shelf"
                            : "Not needed for this curve", juce::dontSendNotification);
}

void QualiaEQEditor::loadAnalyserSettings()
{
    ui::AnalyserSettings a;
    auto& u = proc.uiState;
    a.enabled = (bool) u.getProperty ("anOn", a.enabled);
    a.show = (int) u.getProperty ("anShow", a.show);
    a.order = juce::jlimit (11, 15, (int) u.getProperty ("anOrder", a.order));
    a.speed = (int) u.getProperty ("anSpeed", a.speed);
    a.tilt = (float) (double) u.getProperty ("anTilt", a.tilt);
    a.range = (float) (double) u.getProperty ("anRange", a.range);
    display.setAnalyser (a);
}

void QualiaEQEditor::saveAnalyserSettings()
{
    const auto& a = display.analyserSettings();
    auto& u = proc.uiState;
    u.setProperty ("anOn", a.enabled, nullptr);
    u.setProperty ("anShow", a.show, nullptr);
    u.setProperty ("anOrder", a.order, nullptr);
    u.setProperty ("anSpeed", a.speed, nullptr);
    u.setProperty ("anTilt", a.tilt, nullptr);
    u.setProperty ("anRange", a.range, nullptr);
}

void QualiaEQEditor::showAnalyserMenu()
{
    const auto a = display.analyserSettings();
    juce::PopupMenu m, show, size, speed, tilt, range;
    show.addItem (10, "Input", true, a.show == 0);
    show.addItem (11, "Output", true, a.show == 1);
    show.addItem (12, "Input + Output", true, a.show == 2);
    for (int o = 11; o <= 15; ++o) size.addItem (20 + o, juce::String (1 << o) + " points", true, a.order == o);
    speed.addItem (40, "Fast", true, a.speed == 0);
    speed.addItem (41, "Medium", true, a.speed == 1);
    speed.addItem (42, "Slow", true, a.speed == 2);
    tilt.addItem (50, "0 dB/oct (flat)", true, a.tilt == 0.0f);
    tilt.addItem (51, "3 dB/oct (pink)", true, a.tilt == 3.0f);
    tilt.addItem (52, "4.5 dB/oct", true, a.tilt == 4.5f);
    range.addItem (60, "60 dB", true, a.range == 60.0f);
    range.addItem (61, "90 dB", true, a.range == 90.0f);
    range.addItem (62, "120 dB", true, a.range == 120.0f);

    m.addSectionHeader ("Analyser");
    m.addItem (1, "Show analyser", true, a.enabled);
    m.addItem (2, "Freeze", a.enabled, a.freeze);
    m.addSeparator();
    m.addSubMenu ("Display", show, a.enabled);
    m.addSubMenu ("FFT size", size, a.enabled);
    m.addSubMenu ("Averaging", speed, a.enabled);
    m.addSubMenu ("Slope tilt", tilt, a.enabled);
    m.addSubMenu ("Range", range, a.enabled);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (analyserButton), [this] (int r)
    {
        if (r == 0) return;
        auto s = display.analyserSettings();
        if (r == 1) s.enabled = ! s.enabled;
        else if (r == 2) s.freeze = ! s.freeze;
        else if (r >= 10 && r <= 12) s.show = r - 10;
        else if (r >= 31 && r <= 35) s.order = r - 20;
        else if (r >= 40 && r <= 42) s.speed = r - 40;
        else if (r == 50) s.tilt = 0.0f;
        else if (r == 51) s.tilt = 3.0f;
        else if (r == 52) s.tilt = 4.5f;
        else if (r == 60) s.range = 60.0f;
        else if (r == 61) s.range = 90.0f;
        else if (r == 62) s.range = 120.0f;
        display.setAnalyser (s);
        saveAnalyserSettings();
        display.repaint();
    });
}

void QualiaEQEditor::timerCallback()
{
    if (proc.designVersion.load() != lastVersion)
    {
        lastVersion = proc.designVersion.load();
        auto s = proc.getSnapshot();
        display.setSnapshot (s);
        netTable.setSnapshot (s);
        updateSummary();
    }
    if (latencyButton.getToggleState() != proc.isLowLatency())
        latencyButton.setToggleState (proc.isLowLatency(), juce::dontSendNotification);
    if (display.pollAnalyser (proc)) display.repaint();
    display.setBypassed (bypassButton.getToggleState());
    meters.update (proc);
    if (filePanel) filePanel->tick();
}

void QualiaEQEditor::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    g.fillAll (P.bg);

    // header
    auto header = getLocalBounds().removeFromTop (52);
    g.setColour (P.panel);
    g.fillRect (header);
    g.setColour (P.panelEdge);
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());

    // Qualia mark: concentric circles as in the logo
    const float cx = 34.0f, cy = 26.0f, s = 15.0f / 150.0f;
    g.setColour (juce::Colour (0xff36b374));
    g.fillEllipse (cx - 150 * s, cy - 150 * s, 300 * s, 300 * s);
    g.setColour (juce::Colour (0xff231f20));
    g.fillEllipse (cx - 90 * s, cy - 90 * s, 180 * s, 180 * s);
    g.setColour (juce::Colours::white);
    g.fillEllipse (cx - 30 * s, cy - 30 * s, 60 * s, 60 * s);
    g.fillEllipse (cx - 30 * s, cy + 90 * s - 30 * s, 60 * s, 60 * s);

    g.setColour (P.text);
    g.setFont (ui::Fonts::get().semibold (19.0f));
    g.drawText ("QualiaEQ", 58, 9, 120, 22, juce::Justification::centredLeft);
    g.setColour (P.textDim);
    g.setFont (ui::Fonts::get().regular (10.5f));
    g.drawText ("TIME-CONSTANT EQUALISER  v" + juce::String (QEQ_VERSION), 59, 29, 260, 14, juce::Justification::centredLeft);
}

void QualiaEQEditor::resized()
{
    auto r = getLocalBounds();
    about.setBounds (r);
    auto header = r.removeFromTop (52);
    aboutLink.setBounds (12, 6, 250, 40);

    // header controls
    {
        auto h = header.reduced (14, 12);
        themeButton.setBounds (h.removeFromRight (64));
        h.removeFromRight (8);
        analyserButton.setBounds (h.removeFromRight (92));
        h.removeFromRight (8);
        latencyButton.setBounds (h.removeFromRight (104));
        h.removeFromRight (8);
        bypassButton.setBounds (h.removeFromRight (78));
        const int segW = 62, total = segW * (int) modeButtons.size();
        int x = std::max (290, (h.getX() + h.getRight()) / 2 - total / 2 + 40);
        for (auto& b : modeButtons) { b.setBounds (x, h.getY(), segW, h.getHeight()); x += segW; }
    }

    r.reduce (12, 12);
    if (filePanel)
    {
        filePanel->setBounds (r.removeFromTop (252));
        r.removeFromTop (10);
        tonePanel->setBounds (r);
    }
    auto meterCol = r.removeFromRight (84);
    r.removeFromRight (10);
    auto bottom = r.removeFromBottom (214);
    r.removeFromBottom (10);
    display.setBounds (r);
    meters.setBounds (meterCol.withTop (r.getY()).withBottom (r.getBottom()));
    meterCard.setBounds (meterCol.withTop (bottom.getY()).withBottom (bottom.getBottom()));
    {
        auto m = meterCard.getLocalBounds().reduced (8, 0).withTrimmedTop (32).withTrimmedBottom (10);
        for (auto* b : { &meterPeak, &meterRms, &meterVu })
        {
            b->setBounds (m.removeFromTop (26));
            m.removeFromTop (4);
        }
        m.removeFromTop (6);
        vuRefLabel.setBounds (m.removeFromTop (16));
        vuRefBox.setBounds (m.removeFromTop (26));
    }

    const int curveW = juce::jlimit (380, 470, (int) (bottom.getWidth() * 0.32));
    curveCard.setBounds (bottom.removeFromLeft (curveW));
    bottom.removeFromLeft (10);
    outCard.setBounds (bottom.removeFromRight (226));
    bottom.removeFromRight (10);
    tcCard.setBounds (bottom);

    // curve card
    {
        auto c = curveCard.content();
        appliedLabel.setBounds (c.removeFromTop (16));
        appliedBox.setBounds (c.removeFromTop (28));
        c.removeFromTop (6);
        auto lrow = c.removeFromTop (18);
        swapButton.setBounds (lrow.removeFromRight (58).withTrimmedBottom (-2));
        wantedLabel.setBounds (lrow);
        c.removeFromTop (2);
        wantedBox.setBounds (c.removeFromTop (28));
        c.removeFromTop (8);
        summary.setBounds (c.removeFromTop (34));
        infoLine.setBounds (c.removeFromTop (18));
    }
    // time constant card
    {
        auto t = tcCard.getLocalBounds().reduced (12, 0).removeFromTop (34).withTrimmedTop (8);
        tabCustom.setBounds (t.removeFromRight (110).withHeight (22));
        tabNet.setBounds (t.removeFromRight (100).withHeight (22));
        auto c = tcCard.content();
        netTable.setBounds (c);
        customEditor.setBounds (c);
    }
    // output card
    {
        auto c = outCard.content();
        infraLabel.setBounds (c.removeFromTop (16));
        infraSlider.setBounds (c.removeFromTop (28));
        infraNote.setBounds (c.removeFromTop (30)); // two lines
        c.removeFromTop (6);
        gainLabel.setBounds (c.removeFromTop (16));
        gainSlider.setBounds (c.removeFromTop (28));
    }
}
}
