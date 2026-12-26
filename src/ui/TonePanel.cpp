// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "TonePanel.h"

namespace qeq::ui
{
namespace
{
enum Col { cTime = 1, cLen, cSignal, cFreq, cNominal, cL, cR, cPhase, cConf, cUse, cRef, cShould, cDev, cAfter };

const juce::String minus = juce::String::fromUTF8 ("\xe2\x88\x92");
const juce::String dot = juce::String::fromUTF8 ("  \xc2\xb7  ");

juce::String signedDb (double v, int dec = 2)
{
    if (std::abs (v) < 0.5 * std::pow (10.0, -dec)) v = 0.0;
    return (v < 0 ? minus : (v > 0 ? juce::String ("+") : juce::String())) + juce::String (std::abs (v), dec);
}

juce::String dbfs (double v) { return v <= -199.0 ? juce::String ("-") : (v < 0 ? minus : juce::String()) + juce::String (std::abs (v), 2); }

juce::String hzText (double f)
{
    if (f <= 0) return "-";
    if (f < 100.0) return juce::String (f, 2) + " Hz";
    if (f < 1000.0) return juce::String (f, 1) + " Hz";
    return juce::String (f, 0) + " Hz";
}

juce::String nominalText (double f)
{
    if (f <= 0) return {};
    const double n = nominalFrequency (f);
    if (n <= 0) return {};
    juce::String s = n >= 1000.0 ? juce::String (n / 1000.0, n == std::floor (n / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : juce::String (n, n == std::floor (n) ? 0 : 1) + " Hz";
    const double pc = (f / n - 1.0) * 100.0;
    if (std::abs (pc) >= 0.1) s << "  " << signedDb (pc, 1) << "%";
    return s;
}

juce::String timeText (double t)
{
    const int m = (int) (t / 60.0);
    const double s = t - m * 60.0;
    return juce::String (m) + ":" + (s < 10 ? "0" : "") + juce::String (s, 1);
}

juce::String markerLabel (const ToneEvent& e)
{
    switch (e.kind)
    {
        case SegmentKind::DolbyA: return "Dolby A";
        case SegmentKind::DolbyB: return "Dolby B";
        case SegmentKind::DolbyC: case SegmentKind::DolbyCOld: return "Dolby C";
        case SegmentKind::DolbyS: return "Dolby S";
        case SegmentKind::DolbySR: return "Dolby SR noise";
        case SegmentKind::Noise: return "Noise";
        case SegmentKind::Sweep: return "Sweep";
        case SegmentKind::Tone: break;
    }
    const double n = nominalFrequency (e.frequency);
    const double f = n > 0 ? n : e.frequency;
    return f >= 1000.0 ? juce::String (f / 1000.0, f == std::floor (f / 1000.0) * 1000.0 ? 0 : 1) + "k" : juce::String (f, f == std::floor (f) ? 0 : 1);
}

const char* speedTokens[] = { "", "30 ips", "15 ips", "7.5 ips", "3.75 ips", "1.875 ips", "cassette" };
}

// ================================================================ analysis
ToneAnalysisResult analyseFileNow (juce::AudioFormatManager& fm, const juce::File& file, double seconds,
                                   std::function<bool (double)> progress)
{
    ToneAnalysisResult res;
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr) { res.error = "Cannot read " + file.getFileName(); return res; }
    const double fs = reader->sampleRate;
    const int nCh = (int) juce::jlimit (1u, 2u, reader->numChannels);
    res.sampleRate = fs;
    res.numChannels = nCh;
    res.fileChannels = (int) reader->numChannels;
    const juce::int64 total = seconds > 0 ? juce::jmin (reader->lengthInSamples, (juce::int64) (seconds * fs)) : reader->lengthInSamples;
    res.analysedSeconds = (double) total / fs;

    ToneAnalyzer an (fs, nCh);
    const int blk = 1 << 16;
    juce::AudioBuffer<float> buf (nCh, blk);
    for (juce::int64 pos = 0; pos < total; pos += blk)
    {
        const int n = (int) juce::jmin ((juce::int64) blk, total - pos);
        reader->read (&buf, 0, n, pos, true, nCh > 1);
        const float* d[2] = { buf.getReadPointer (0), buf.getReadPointer (nCh > 1 ? 1 : 0) };
        an.process (d, n);
        if (progress && ! progress (0.9 * (double) (pos + n) / (double) total)) { res.error = "Cancelled"; return res; }
    }
    auto segs = an.finish();
    // Dolby tones and SR noise need the raw samples
    for (auto& s : segs)
    {
        if (! ToneAnalyzer::needsRefinement (s)) continue;
        const juce::int64 a = (juce::int64) (s.start * fs);
        const int n = (int) juce::jmin ((juce::int64) (30.0 * fs), (juce::int64) (s.duration * fs));
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, a, true, true);
        ToneAnalyzer::refineSegment (s, b.getReadPointer (juce::jmin (s.channel, b.getNumChannels() - 1)), n, fs);
    }
    if (progress) progress (1.0);
    res.events = groupEvents (segs, nCh, &an);
    return res;
}

void ToneJob::run()
{
    result = analyseFileNow (formats, file, maxSeconds, [this] (double p)
    {
        progress = p;
        return ! threadShouldExit();
    });
    done = true;
}

// ================================================================ "should be" cell
struct ShouldBeCell : public juce::Label
{
    ShouldBeCell (TonePanel& p) : owner (p)
    {
        setEditable (true, true, false);
        setJustificationType (juce::Justification::centredRight);
        setFont (Fonts::get().semibold (12.5f));
        onTextChange = [this]
        {
            if (row < 0 || row >= (int) owner.rows.size()) return;
            auto t = getText().replace (minus, "-").retainCharacters ("-+.,0123456789").replace (",", ".");
            owner.rows[(size_t) row].shouldBe = juce::jlimit (-60.0, 30.0, t.getDoubleValue());
            owner.recompute();
        };
    }
    void update (int r)
    {
        row = r;
        const auto& P = owner.laf.pal();
        const bool isRef = row == owner.refRow;
        setEditable (! isRef, ! isRef, false);
        setText (isRef ? juce::String ("0.00 ref") : signedDb (owner.rows[(size_t) row].shouldBe), juce::dontSendNotification);
        setColour (juce::Label::textColourId, isRef ? P.textDim : P.accentText);
        setColour (juce::Label::backgroundWhenEditingColourId, P.graphBg);
        setColour (juce::Label::textWhenEditingColourId, P.text);
        setColour (juce::Label::outlineWhenEditingColourId, P.accent);
        setTooltip (isRef ? "Reference tone: other levels are relative to it"
                          : "Level this tone should have relative to the reference, as written on the box or test-tape sheet. Click to edit.");
    }
    void paint (juce::Graphics& g) override
    {
        if (! isBeingEdited() && row != owner.refRow)
        {
            g.setColour (owner.laf.pal().accentSoft);
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f, 3.0f), 3.0f);
        }
        juce::Label::paint (g);
    }
    TonePanel& owner;
    int row = -1;
};

// ================================================================ panel
TonePanel::TonePanel (QualiaLookAndFeel& l, QualiaEQProcessor& p, FilePanel& fp, juce::PropertiesFile* pf)
    : laf (l), proc (p), filePanel (fp), props (pf)
{
    setWantsKeyboardFocus (true);
    auto& F = Fonts::get();
    title.setText ("LINE-UP TONES", juce::dontSendNotification);
    title.setFont (F.semibold (13.0f));
    for (auto* lb : { &fitLabel, &familyLabel, &speedLabel, &othersLabel, &suggLabel, &rangeLabel })
    {
        lb->setFont (F.semibold (11.0f));
        addAndMakeVisible (*lb);
    }
    rangeLabel.setText ("ANALYSE", juce::dontSendNotification);
    fitLabel.setText ("FIT WITH", juce::dontSendNotification);
    familyLabel.setText ("CURVES", juce::dontSendNotification);
    speedLabel.setText ("TAPE SPEED", juce::dontSendNotification);
    othersLabel.setText ("SET OTHER TONES TO", juce::dontSendNotification);
    suggLabel.setText ("SUGGESTED CORRECTION", juce::dontSendNotification);
    status.setFont (F.regular (12.0f));
    notes.setFont (F.regular (12.0f));
    notes.setJustificationType (juce::Justification::topLeft);
    notes.setMinimumHorizontalScale (1.0f);
    for (auto* c : std::initializer_list<juce::Component*> { &title, &status, &notes, &rangeBox, &familyBox, &speedBox, &analyseButton,
                                                             &closeButton, &applyButton, &fitAvg, &fitL, &fitR, &others0, &othersM10,
                                                             &othersM20, &keepApplied, &progress, &table, &suggestions })
        addAndMakeVisible (*c);

    rangeBox.addItemList ({ "First 2 minutes", "First 5 minutes", "First 10 minutes", "Whole file" }, 1);
    familyBox.addItemList ({ "Tape and cassette", "Disc (RIAA, pre-RIAA, 78)", "Emphasis and FM", "All curves" }, 1);
    speedBox.addItemList ({ "Any", "30 ips", "15 ips", "7.5 ips", "3.75 ips", "1.875 ips", "Cassette" }, 1);
    rangeBox.setTooltip ("How much of the file to scan. Line-up tones are normally in the first minutes.");
    familyBox.setTooltip ("Which curves the suggestions may use, for both the replay EQ and the correct EQ.");
    speedBox.setTooltip ("Limit the suggestions to curves for this tape speed.");
    keepApplied.setTooltip ("On: the replay EQ is taken as known (the \"Already decoded with\" curve) and only the correct curve is searched.\n"
                            "Off: both are searched.");
    analyseButton.setTooltip ("Scan the file again");
    applyButton.setTooltip ("Set the curves of the selected suggestion (double-click a suggestion does the same)");
    fitAvg.setTooltip ("Fit the average of both channels (power average)");
    fitL.setTooltip ("Fit the left channel only");
    fitR.setTooltip ("Fit the right channel only");
    others0.setTooltip ("Every tone except the reference should be at the reference level");
    othersM10.setTooltip ("Every tone except the reference should be 10 dB below it (typical test-tape frequency section)");
    othersM20.setTooltip ("Every tone except the reference should be 20 dB below it");

    const int r = props ? props->getIntValue ("tones.range", 1) : 1;
    rangeBox.setSelectedId (juce::jlimit (1, 4, r), juce::dontSendNotification);
    familyBox.setSelectedId (props ? juce::jlimit (1, 4, props->getIntValue ("tones.family", 1)) : 1, juce::dontSendNotification);
    speedBox.setSelectedId (props ? juce::jlimit (1, 7, props->getIntValue ("tones.speed", 1)) : 1, juce::dontSendNotification);
    keepApplied.setToggleState (props && props->getBoolValue ("tones.keepApplied", false), juce::dontSendNotification);
    fitChannel = props ? juce::jlimit (0, 2, props->getIntValue ("tones.fit", 0)) : 0;

    rangeBox.onChange = [this] { saveOptions(); };
    for (auto* c : { &familyBox, &speedBox }) c->onChange = [this] { saveOptions(); recompute(); };
    keepApplied.onClick = [this] { saveOptions(); recompute(); };
    analyseButton.onClick = [this] { startAnalysis(); };
    closeButton.onClick = [this] { close(); };
    applyButton.onClick = [this] { applySelected(); };
    int idx = 0;
    for (auto* b : { &fitAvg, &fitL, &fitR })
    {
        b->setClickingTogglesState (false);
        b->onClick = [this, idx] { fitChannel = idx; saveOptions(); recompute(); };
        ++idx;
    }
    others0.onClick = [this] { setOthers (0.0); };
    othersM10.onClick = [this] { setOthers (-10.0); };
    othersM20.onClick = [this] { setOthers (-20.0); };

    auto& H = table.getHeader();
    auto add = [&] (int id, const char* name, int w, int flags = juce::TableHeaderComponent::visible)
    { H.addColumn (juce::String::fromUTF8 (name), id, w, 30, -1, flags | juce::TableHeaderComponent::notSortable); };
    add (cTime, "Time", 50);
    add (cLen, "Length", 46);
    add (cSignal, "Signal", 112);
    add (cFreq, "Frequency", 78);
    add (cNominal, "Nominal", 84);
    add (cL, "L dBFS", 58);
    add (cR, "R dBFS", 58);
    add (cPhase, "L\xe2\x88\x92R", 50);
    add (cConf, "Conf.", 44);
    add (cUse, "Use", 34);
    add (cRef, "Ref", 32);
    add (cShould, "Should be", 70);
    add (cDev, "Deviation", 66);
    add (cAfter, "After", 58);
    H.setStretchToFitActive (false);
    table.setModel (this);
    table.setRowHeight (26);
    table.setHeaderHeight (24);
    table.getHeader().setPopupMenuActive (false);
    table.setMultipleSelectionEnabled (false);

    suggestions.setModel (&suggestionModel);
    suggestions.setRowHeight (46);

    applyPalette();
    setVisible (false);
}

TonePanel::~TonePanel()
{
    stopTimer();
    job.reset();
    table.setModel (nullptr);
    suggestions.setModel (nullptr);
}

void TonePanel::saveOptions()
{
    if (props == nullptr) return;
    props->setValue ("tones.range", rangeBox.getSelectedId());
    props->setValue ("tones.family", familyBox.getSelectedId());
    props->setValue ("tones.speed", speedBox.getSelectedId());
    props->setValue ("tones.keepApplied", keepApplied.getToggleState());
    props->setValue ("tones.fit", fitChannel);
}

void TonePanel::applyPalette()
{
    const auto& P = laf.pal();
    title.setColour (juce::Label::textColourId, P.text);
    for (auto* lb : { &fitLabel, &familyLabel, &speedLabel, &othersLabel, &suggLabel, &rangeLabel, &status })
        lb->setColour (juce::Label::textColourId, P.textDim);
    notes.setColour (juce::Label::textColourId, P.text);
    progress.setColour (juce::ProgressBar::foregroundColourId, P.accent);
    progress.setColour (juce::ProgressBar::backgroundColourId, P.graphBg);
    for (auto* lb : { (juce::ListBox*) &table, &suggestions })
    {
        lb->setColour (juce::ListBox::backgroundColourId, P.graphBg);
        lb->setColour (juce::ListBox::outlineColourId, P.panelEdge);
        lb->setOutlineThickness (1);
    }
    auto& H = table.getHeader();
    H.setColour (juce::TableHeaderComponent::backgroundColourId, P.panel);
    H.setColour (juce::TableHeaderComponent::textColourId, P.textDim);
    H.setColour (juce::TableHeaderComponent::outlineColourId, P.panelEdge);
    H.setColour (juce::TableHeaderComponent::highlightColourId, P.accentSoft);
    table.updateContent();
    table.repaint();
    suggestions.repaint();
    repaint();
}

void TonePanel::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    g.fillAll (P.bg);
    auto r = getLocalBounds().toFloat();
    g.setColour (P.panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    g.drawHorizontalLine (44, r.getX() + 1, r.getRight() - 1);

    if (rows.empty() && job == nullptr)
    {
        g.setColour (P.textDim);
        g.setFont (Fonts::get().regular (13.0f));
        auto t = table.getBounds().toFloat();
        g.drawFittedText (proc.loadedFile.existsAsFile()
                              ? (result.error.isNotEmpty() ? result.error : juce::String ("No line-up tones found in the analysed part of the file."))
                              : juce::String ("Open a file first."),
                          t.reduced (20).toNearestInt(), juce::Justification::centred, 3);
    }
}

void TonePanel::resized()
{
    auto r = getLocalBounds().reduced (12, 0);
    auto top = r.removeFromTop (44).reduced (0, 8);
    title.setBounds (top.removeFromLeft (120));
    closeButton.setBounds (top.removeFromRight (74));
    top.removeFromRight (16);
    rangeLabel.setBounds (top.removeFromLeft (62));
    rangeBox.setBounds (top.removeFromLeft (150));
    top.removeFromLeft (8);
    analyseButton.setBounds (top.removeFromLeft (86));
    top.removeFromLeft (10);
    progress.setBounds (top.removeFromLeft (120).reduced (0, 6));
    top.removeFromLeft (10);
    status.setBounds (top);

    r.removeFromTop (10);
    r.removeFromBottom (12);
    auto side = r.removeFromRight (juce::jlimit (320, 400, getWidth() - 12 - 12 - 864));
    r.removeFromRight (12);
    table.setBounds (r);

    auto line = [&] (int h) { auto a = side.removeFromTop (h); side.removeFromTop (4); return a; };
    fitLabel.setBounds (line (14));
    {
        auto a = line (26);
        fitAvg.setBounds (a.removeFromLeft (56));
        a.removeFromLeft (4);
        fitL.setBounds (a.removeFromLeft (40));
        a.removeFromLeft (4);
        fitR.setBounds (a.removeFromLeft (40));
    }
    side.removeFromTop (4);
    {
        auto a = line (14);
        familyLabel.setBounds (a.removeFromLeft (a.getWidth() * 3 / 5));
        speedLabel.setBounds (a);
    }
    {
        auto a = line (26);
        familyBox.setBounds (a.removeFromLeft (a.getWidth() * 3 / 5 - 6));
        a.removeFromLeft (6);
        speedBox.setBounds (a);
    }
    keepApplied.setBounds (line (22));
    side.removeFromTop (4);
    othersLabel.setBounds (line (14));
    {
        auto a = line (26);
        others0.setBounds (a.removeFromLeft (62));
        a.removeFromLeft (4);
        othersM10.setBounds (a.removeFromLeft (66));
        a.removeFromLeft (4);
        othersM20.setBounds (a.removeFromLeft (66));
    }
    side.removeFromTop (6);
    suggLabel.setBounds (line (14));
    applyButton.setBounds (side.removeFromBottom (28));
    side.removeFromBottom (6);
    notes.setBounds (side.removeFromBottom (juce::jlimit (60, 140, side.getHeight() / 3)));
    side.removeFromBottom (6);
    suggestions.setBounds (side);
}

bool TonePanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

void TonePanel::open()
{
    setVisible (true);
    toFront (false);
    filePanel.setTonesOpen (true);
    if (proc.loadedFile.existsAsFile() && proc.loadedFile != analysedFile && job == nullptr) startAnalysis();
    updateMarkers();
}

void TonePanel::close()
{
    setVisible (false);
    filePanel.setTonesOpen (false);
    if (onClose) onClose();
}

void TonePanel::fileChanged()
{
    job.reset();
    stopTimer();
    rows.clear();
    result = {};
    inference = {};
    suggestionMap.clear();
    refRow = -1;
    analysedFile = juce::File();
    table.updateContent();
    suggestions.updateContent();
    notes.setText ({}, juce::dontSendNotification);
    status.setText ({}, juce::dontSendNotification);
    progressValue = 0.0;
    if (isVisible()) startAnalysis();
    repaint();
}

void TonePanel::startAnalysis()
{
    if (! proc.loadedFile.existsAsFile()) { status.setText ("No file loaded.", juce::dontSendNotification); repaint(); return; }
    static const double secs[] = { 120.0, 300.0, 600.0, 0.0 };
    job = std::make_unique<ToneJob> (proc.formatManager, proc.loadedFile, secs[juce::jlimit (0, 3, rangeBox.getSelectedId() - 1)]);
    analysedFile = proc.loadedFile;
    rows.clear();
    table.updateContent();
    status.setText ("Analysing...", juce::dontSendNotification);
    analyseButton.setEnabled (false);
    job->startThread();
    startTimerHz (15);
    repaint();
}

void TonePanel::timerCallback()
{
    if (job == nullptr) { stopTimer(); return; }
    progressValue = job->progress.load();
    if (! job->done.load()) return;
    stopTimer();
    auto res = std::move (job->result);
    job.reset();
    analyseButton.setEnabled (true);
    setResult (std::move (res));
}

void TonePanel::setResult (ToneAnalysisResult res)
{
    result = std::move (res);
    analysedFile = proc.loadedFile;
    rows.clear();
    for (auto& e : result.events)
    {
        ToneRow r;
        r.ev = e;
        r.use = e.kind == SegmentKind::Tone; // Dolby tones sit at Dolby level: shown, not fitted
        rows.push_back (r);
    }
    refRow = pickReference (result.events);
    if (refRow >= 0) rows[(size_t) refRow].use = true;
    if (result.error.isEmpty())
    {
        juce::String s = juce::String ((int) rows.size()) + (rows.size() == 1 ? " signal" : " signals") + " in the first "
                       + timeText (result.analysedSeconds);
        if (result.fileChannels > 2) s << dot << "channels 1 and 2 analysed";
        status.setText (s, juce::dontSendNotification);
    }
    else status.setText (result.error, juce::dontSendNotification);
    progressValue = 1.0;
    selectedSuggestion = 0;
    table.updateContent();
    recompute();
    updateMarkers();
    repaint();
}

bool TonePanel::usable (int row) const
{
    return row >= 0 && row < (int) rows.size() && isToneLike (rows[(size_t) row].ev.kind);
}

double TonePanel::measured (const ToneEvent& e) const
{
    const bool l = e.has[0], r = e.has[1];
    if (fitChannel == 1 && l) return e.levelDb[0];
    if (fitChannel == 2 && r) return e.levelDb[1];
    if (l && r) return 10.0 * std::log10 (0.5 * (std::pow (10.0, e.levelDb[0] / 10.0) + std::pow (10.0, e.levelDb[1] / 10.0)));
    return l ? e.levelDb[0] : e.levelDb[1];
}

void TonePanel::recompute()
{
    for (auto* b : { &fitAvg, &fitL, &fitR }) b->setToggleState (false, juce::dontSendNotification);
    (fitChannel == 1 ? fitL : fitChannel == 2 ? fitR : fitAvg).setToggleState (true, juce::dontSendNotification);
    const bool stereo = result.numChannels > 1;
    fitL.setEnabled (stereo);
    fitR.setEnabled (stereo);

    std::vector<ToneMeasurement> tm;
    toneIndex.clear();
    int ref = -1;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        if (! usable (i) || ! rows[(size_t) i].use) continue;
        const auto& r = rows[(size_t) i];
        if (i == refRow) ref = (int) tm.size();
        tm.push_back ({ r.ev.frequency, measured (r.ev), i == refRow ? 0.0 : r.shouldBe, juce::jmax (0.05, r.ev.confidence) });
        toneIndex.push_back (i);
    }
    inference = {};
    if (ref >= 0)
    {
        InferenceOptions o;
        o.family = (CurveFamily) juce::jlimit (0, 3, familyBox.getSelectedId() - 1);
        o.speed = speedTokens[juce::jlimit (0, 6, speedBox.getSelectedId() - 1)];
        o.sampleRate = result.sampleRate > 0 ? result.sampleRate : 48000.0;
        if (keepApplied.getToggleState()) o.fixedApplied = (int) proc.apvts.getRawParameterValue ("applied")->load();
        inference = inferCorrection (tm, ref, o);
    }

    // merged list: library pairs and the custom fit, best first
    suggestionMap.clear();
    for (int i = 0; i < (int) inference.standards.size(); ++i) suggestionMap.push_back (i);
    if (inference.customValid)
    {
        auto it = suggestionMap.begin();
        while (it != suggestionMap.end() && inference.standards[(size_t) *it].rmsResidualDb <= inference.custom.rmsResidualDb) ++it;
        suggestionMap.insert (it, -1);
    }
    selectedSuggestion = juce::jlimit (0, juce::jmax (0, (int) suggestionMap.size() - 1), selectedSuggestion);
    suggestions.updateContent();
    if (! suggestionMap.empty()) suggestions.selectRow (selectedSuggestion, true, true);
    else suggestions.deselectAllRows();

    juce::StringArray n;
    for (auto& w : eventWarnings (result.events, refRow)) n.add (w);
    for (auto& w : inference.notes) n.add (w);
    if (refRow < 0 && ! rows.empty()) n.add ("No tone to use as reference.");
    else if (! rows.empty() && toneIndex.size() < 2) n.add ("Tick Use on at least one tone besides the reference.");
    baseNotes = n.joinIntoString ("\n");
    updateApply();
    table.updateContent();
    table.repaint();
    updateMarkers();
}

void TonePanel::updateApply()
{
    applyButton.setEnabled (! suggestionMap.empty());
    juce::String n = baseNotes;
    if (selectedSuggestion >= 0 && selectedSuggestion < (int) suggestionMap.size())
    {
        const int k = suggestionMap[(size_t) selectedSuggestion];
        if (k >= 0 && ! inference.standards[(size_t) k].equivalents.empty())
        {
            juce::StringArray eq;
            for (auto& e : inference.standards[(size_t) k].equivalents) eq.add (juce::String (e).replace ("Replayed as ", "").replace (", should be ", juce::String::fromUTF8 (" \xe2\x86\x92 ")));
            n << (n.isEmpty() ? "" : "\n") << "Same response: " << eq.joinIntoString ("; ");
        }
    }
    notes.setText (n, juce::dontSendNotification);
    table.repaint();
}

void TonePanel::setOthers (double db)
{
    for (int i = 0; i < (int) rows.size(); ++i)
        if (i != refRow && usable (i) && rows[(size_t) i].ev.kind == SegmentKind::Tone) rows[(size_t) i].shouldBe = db;
    recompute();
}

void TonePanel::updateMarkers()
{
    std::vector<WaveMarker> m;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const auto& r = rows[(size_t) i];
        WaveMarker w;
        w.start = r.ev.start;
        w.duration = r.ev.duration;
        w.label = markerLabel (r.ev);
        if (i == refRow) w.label << " (ref)";
        w.dolby = r.ev.kind != SegmentKind::Tone && r.ev.kind != SegmentKind::Sweep && r.ev.kind != SegmentKind::Noise;
        w.dim = ! (usable (i) && r.use);
        m.push_back (w);
    }
    auto& wave = filePanel.waveform();
    wave.setMarkers (isVisible() ? m : std::vector<WaveMarker> {}, table.getSelectedRow());
    wave.onMarkerClicked = [this] (int i) { selectEvent (i, false); };
}

void TonePanel::selectEvent (int row, bool seek)
{
    if (row < 0 || row >= (int) rows.size()) return;
    if (table.getSelectedRow() != row) table.selectRow (row, false, true);
    auto& wave = filePanel.waveform();
    wave.setSelectedMarker (row);
    const auto& e = rows[(size_t) row].ev;
    wave.showRange (e.start, e.start + e.duration);
    if (seek) proc.transport.setPosition (e.start);
}

void TonePanel::applySelected()
{
    if (selectedSuggestion < 0 || selectedSuggestion >= (int) suggestionMap.size()) return;
    const int k = suggestionMap[(size_t) selectedSuggestion];
    auto setChoice = [&] (const char* id, int idx)
    {
        auto* prm = proc.apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) idx));
    };
    juce::String label;
    if (k < 0)
    {
        CustomCurveData d;
        for (auto& c : d.corners) c.enabled = false;
        size_t i = 0;
        for (auto& f : inference.custom.customFactors)
            if (i < d.corners.size()) d.corners[i++] = { true, (int) f.type, f.tau * 1e6 };
        d.refAt1k = true;
        proc.setCustom (d);
        setChoice ("applied", 0);
        setChoice ("wanted", customCurveIndex());
        if (onCustomApplied) onCustomApplied();
        label = inference.custom.label;
    }
    else
    {
        const auto& s = inference.standards[(size_t) k];
        setChoice ("applied", s.applied);
        setChoice ("wanted", s.wanted);
        label = s.label;
    }
    status.setText ("Applied: " + label, juce::dontSendNotification);
}

// ---------------------------------------------------------------- table model
int TonePanel::getNumRows() { return (int) rows.size(); }

void TonePanel::paintRowBackground (juce::Graphics& g, int row, int w, int h, bool selected)
{
    const auto& P = laf.pal();
    if (selected) g.fillAll (P.accentSoft);
    else if (row % 2) g.fillAll (P.panel.withAlpha (0.35f));
    if (row == refRow)
    {
        g.setColour (P.accent);
        g.fillRect (0, 0, 3, h);
    }
    g.setColour (P.grid);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
}

void TonePanel::paintCell (juce::Graphics& g, int row, int col, int w, int h, bool)
{
    if (row < 0 || row >= (int) rows.size()) return;
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    const auto& r = rows[(size_t) row];
    const auto& e = r.ev;
    const bool tone = usable (row);
    juce::String t;
    juce::Colour c = P.text;
    auto just = juce::Justification::centredRight;
    g.setFont (F.regular (12.5f));

    // deviation / residual of this row in the current fit
    int mi = -1;
    for (int k = 0; k < (int) toneIndex.size(); ++k) if (toneIndex[(size_t) k] == row) mi = k;

    switch (col)
    {
        case cTime: t = timeText (e.start); break;
        case cLen: t = juce::String (e.duration, 1) + " s"; c = P.textDim; break;
        case cSignal:
            just = juce::Justification::centredLeft;
            t = segmentKindName (e.kind);
            if (e.kind == SegmentKind::Sweep) t << "  " << hzText (e.frequency) << " - " << hzText (e.frequencyEnd);
            if (e.kind != SegmentKind::Tone && e.kind != SegmentKind::Sweep && e.kind != SegmentKind::Noise) c = P.error;
            g.setFont (F.semibold (12.5f));
            break;
        case cFreq: t = e.kind == SegmentKind::Noise || e.kind == SegmentKind::DolbySR ? juce::String ("-") : hzText (e.frequency); break;
        case cNominal: t = tone ? nominalText (e.frequency) : juce::String(); c = P.textDim; just = juce::Justification::centredLeft; break;
        case cL: t = e.has[0] ? dbfs (e.levelDb[0]) : juce::String ("-"); break;
        case cR: t = result.numChannels > 1 && e.has[1] ? dbfs (e.levelDb[1]) : juce::String ("-"); break;
        case cPhase:
            t = std::isnan (e.phaseLRDeg) ? juce::String ("-") : signedDb (e.phaseLRDeg, 1) + juce::String::fromUTF8 ("\xc2\xb0");
            if (! std::isnan (e.phaseLRDeg) && std::abs (e.phaseLRDeg) > 30.0) c = P.warn;
            break;
        case cConf:
            t = juce::String (juce::roundToInt (e.confidence * 100.0)) + "%";
            c = e.confidence < 0.5 ? P.error : P.textDim;
            break;
        case cUse:
        case cRef:
        {
            if (! tone) return;
            const bool on = col == cUse ? r.use : row == refRow;
            auto box = juce::Rectangle<float> (0, 0, 14, 14).withCentre ({ w * 0.5f, h * 0.5f });
            if (col == cUse)
            {
                g.setColour (on ? P.accent : P.panelEdge);
                if (on) g.fillRoundedRectangle (box, 3.0f); else g.drawRoundedRectangle (box, 3.0f, 1.2f);
                if (on)
                {
                    juce::Path p;
                    p.startNewSubPath (box.getX() + 3.0f, box.getCentreY());
                    p.lineTo (box.getX() + 6.0f, box.getBottom() - 3.5f);
                    p.lineTo (box.getRight() - 3.0f, box.getY() + 3.5f);
                    g.setColour (P.graphBg);
                    g.strokePath (p, juce::PathStrokeType (1.8f));
                }
            }
            else
            {
                g.setColour (on ? P.accent : P.panelEdge);
                g.drawEllipse (box.reduced (0.5f), 1.2f);
                if (on) g.fillEllipse (box.reduced (3.5f));
            }
            return;
        }
        case cShould: return; // component
        case cDev:
            if (mi >= 0 && mi < (int) inference.deviationDb.size() && row != refRow)
            {
                const double d = inference.deviationDb[(size_t) mi];
                t = signedDb (d);
                c = std::abs (d) > 1.0 ? P.error : P.text;
            }
            break;
        case cAfter:
            if (mi >= 0 && row != refRow && selectedSuggestion < (int) suggestionMap.size())
            {
                const int k = suggestionMap[(size_t) selectedSuggestion];
                const auto& res = k < 0 ? inference.custom.residualDb : inference.standards[(size_t) k].residualDb;
                if (mi < (int) res.size())
                {
                    t = signedDb (res[(size_t) mi]);
                    c = std::abs (res[(size_t) mi]) > 1.0 ? P.error : P.accentText;
                }
            }
            break;
        default: break;
    }
    if (! tone && (col == cDev || col == cAfter)) return;
    if (tone && ! r.use && col != cSignal && col != cTime) c = c.withMultipliedAlpha (0.55f);
    g.setColour (c);
    g.drawText (t, juce::Rectangle<int> (6, 0, w - 12, h), just, true);
}

juce::Component* TonePanel::refreshComponentForCell (int row, int col, bool, juce::Component* existing)
{
    if (col != cShould || ! usable (row))
    {
        delete existing;
        return nullptr;
    }
    auto* cell = dynamic_cast<ShouldBeCell*> (existing);
    if (cell == nullptr)
    {
        delete existing;
        cell = new ShouldBeCell (*this);
    }
    cell->update (row);
    return cell;
}

void TonePanel::cellClicked (int row, int col, const juce::MouseEvent&)
{
    if (! usable (row)) { selectEvent (row, true); return; }
    if (col == cUse && row != refRow)
    {
        rows[(size_t) row].use = ! rows[(size_t) row].use;
        recompute();
        return;
    }
    if (col == cRef && row != refRow)
    {
        // the old reference keeps its "should be" relation: new reference reads 0, others shift
        const double shift = rows[(size_t) row].shouldBe;
        for (auto& r : rows) r.shouldBe -= shift;
        if (refRow >= 0) rows[(size_t) refRow].shouldBe = -shift;
        refRow = row;
        rows[(size_t) row].use = true;
        rows[(size_t) row].shouldBe = 0.0;
        recompute();
        return;
    }
    selectEvent (row, true);
}

void TonePanel::selectedRowsChanged (int lastRow)
{
    if (lastRow >= 0) selectEvent (lastRow, true);
}

// ---------------------------------------------------------------- suggestions
void TonePanel::paintSuggestion (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) suggestionMap.size()) return;
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    const int k = suggestionMap[(size_t) row];
    const auto& s = k < 0 ? inference.custom : inference.standards[(size_t) k];
    if (selected) g.fillAll (P.accentSoft);
    g.setColour (P.grid);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);

    auto r = juce::Rectangle<int> (10, 4, w - 20, h - 8);
    auto top = r.removeFromTop (16);
    g.setFont (F.semibold (12.5f));
    g.setColour (selected ? P.accentText : P.text);
    juce::String head = juce::String (s.rmsResidualDb, 2) + " dB rms" + dot + "max " + juce::String (s.maxResidualDb, 2) + " dB";
    g.drawText (head, top, juce::Justification::centredLeft);
    g.setFont (F.regular (11.0f));
    g.setColour (P.textDim);
    juce::String tagText;
    if (k < 0) tagText = s.exactFit ? "custom, exact fit" : "custom";
    else if (! s.equivalents.empty()) tagText = "+" + juce::String ((int) s.equivalents.size()) + " same response";
    g.drawText (tagText, top, juce::Justification::centredRight);

    juce::String label (s.label);
    if (k >= 0)
    {
        const auto& lib = curveLibrary();
        label = "Replayed " + juce::String (lib[(size_t) s.applied].name) + juce::String::fromUTF8 ("  \xe2\x86\x92  ") + juce::String (lib[(size_t) s.wanted].name);
    }
    g.setFont (F.regular (12.0f));
    g.setColour (P.text);
    g.drawFittedText (label, r, juce::Justification::topLeft, 2, 0.85f);
}
}
