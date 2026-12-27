// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "FilePanel.h"

namespace qeq::ui
{
namespace
{
    juce::String clockText (double t)
    {
        if (t < 0) t = 0;
        const int h = (int) (t / 3600.0);
        const int m = (int) (t / 60.0) % 60;
        const double s = t - h * 3600.0 - m * 60.0;
        return juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":"
             + juce::String (s, 3).paddedLeft ('0', 6);
    }

    juce::String shortTime (double t, double step)
    {
        const int m = (int) (t / 60.0);
        const double s = t - m * 60.0;
        const int dec = step < 0.01 ? 3 : (step < 0.1 ? 2 : (step < 1.0 ? 1 : 0));
        juce::String sec = dec == 0 ? juce::String (juce::roundToInt (s)) : juce::String (s, dec);
        const int intDigits = sec.upToFirstOccurrenceOf (".", false, false).length();
        if (intDigits < 2) sec = "0" + sec;
        return juce::String (m) + ":" + sec;
    }
}

// ------------------------------------------------------------ IconButton
void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over, down);
    auto* q = dynamic_cast<QualiaLookAndFeel*> (&lf);
    const bool on = getToggleState();
    const auto ink = on ? juce::Colour (0xff0f1a14) : (q ? q->pal().text : juce::Colours::white);
    auto r = getLocalBounds().toFloat().reduced (8.0f, 0.0f);
    const float s = 10.0f;
    const bool hasText = getButtonText().isNotEmpty();
    auto iconArea = hasText ? r.removeFromLeft (s + 4.0f) : r;
    const auto c = iconArea.getCentre();
    juce::Path p;
    switch (icon)
    {
        case Icon::Play:
            p.addTriangle (c.x - s * 0.4f, c.y - s * 0.5f, c.x - s * 0.4f, c.y + s * 0.5f, c.x + s * 0.5f, c.y);
            break;
        case Icon::Pause:
            p.addRectangle (c.x - s * 0.45f, c.y - s * 0.5f, s * 0.3f, s);
            p.addRectangle (c.x + s * 0.15f, c.y - s * 0.5f, s * 0.3f, s);
            break;
        case Icon::Stop:
            p.addRectangle (c.x - s * 0.45f, c.y - s * 0.45f, s * 0.9f, s * 0.9f);
            break;
        case Icon::Start:
            p.addRectangle (c.x - s * 0.55f, c.y - s * 0.5f, s * 0.18f, s);
            p.addTriangle (c.x + s * 0.5f, c.y - s * 0.5f, c.x + s * 0.5f, c.y + s * 0.5f, c.x - s * 0.3f, c.y);
            break;
        case Icon::Loop:
        {
            juce::Path a;
            a.addCentredArc (c.x, c.y, s * 0.5f, s * 0.38f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.2f, true);
            g.setColour (ink);
            g.strokePath (a, juce::PathStrokeType (1.5f));
            p.addTriangle (c.x + s * 0.18f, c.y - s * 0.62f, c.x + s * 0.18f, c.y - s * 0.12f, c.x + s * 0.58f, c.y - s * 0.4f);
            break;
        }
        case Icon::Open:
            p.addRoundedRectangle (c.x - s * 0.55f, c.y - s * 0.35f, s * 1.1f, s * 0.8f, 1.5f);
            p.addRectangle (c.x - s * 0.55f, c.y - s * 0.5f, s * 0.45f, s * 0.2f);
            break;
        case Icon::None: break;
    }
    g.setColour (ink.withAlpha (isEnabled() ? 1.0f : 0.4f));
    g.fillPath (p);
    if (hasText)
    {
        g.setFont (Fonts::get().semibold (12.5f));
        g.drawFittedText (getButtonText(), r.toNearestInt(), juce::Justification::centred, 1, 1.0f);
    }
}

// ------------------------------------------------------------ ClockDisplay
void ClockDisplay::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto font = Fonts::get().regular (24.0f);
    g.setFont (font);
    g.setColour (P.text);
    // cell width = widest digit; separators get a narrower fixed cell
    float digitW = 0.0f;
    for (auto c : juce::String ("0123456789"))
        digitW = std::max (digitW, juce::GlyphArrangement::getStringWidth (font, juce::String::charToString (c)));
    const float sepW = digitW * 0.55f;
    float total = 0.0f;
    for (auto c : text) total += juce::CharacterFunctions::isDigit (c) ? digitW : sepW;
    float x = (float) getWidth() - total;
    const float h = (float) getHeight();
    for (auto c : text)
    {
        const float w = juce::CharacterFunctions::isDigit (c) ? digitW : sepW;
        g.drawText (juce::String::charToString (c), juce::Rectangle<float> (x, 0.0f, w, h), juce::Justification::centred, false);
        x += w;
    }
}

// ------------------------------------------------------------ WaveformView
WaveformView::WaveformView (QualiaLookAndFeel& l, QualiaEQProcessor& p) : laf (l), proc (p)
{
    proc.thumbnail.addChangeListener (this);
    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

WaveformView::~WaveformView() { proc.thumbnail.removeChangeListener (this); }

juce::Rectangle<float> WaveformView::waveArea() const { return getLocalBounds().toFloat().withTrimmedTop (16.0f); }

double WaveformView::timeForX (float x) const
{
    auto a = waveArea();
    return viewStart + (double) (x - a.getX()) / a.getWidth() * viewLen;
}

float WaveformView::xForTime (double t) const
{
    auto a = waveArea();
    return a.getX() + (float) ((t - viewStart) / viewLen) * a.getWidth();
}

void WaveformView::fit()
{
    viewStart = 0.0;
    viewLen = juce::jmax (0.01, proc.thumbnail.getTotalLength());
    repaint();
}

void WaveformView::tick (bool follow)
{
    const double t = proc.transport.getCurrentPosition();
    if (follow && proc.transport.isPlaying() && (t > viewStart + viewLen * 0.98 || t < viewStart))
        viewStart = juce::jmax (0.0, t - viewLen * 0.02);
    if (std::abs (t - lastPlayhead) > 1e-4) { lastPlayhead = t; repaint(); }
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto& F = Fonts::get();
    auto r = getLocalBounds().toFloat();
    g.setColour (P.graphBg);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

    const double len = proc.thumbnail.getTotalLength();
    auto a = waveArea().reduced (1.0f, 2.0f);
    if (len <= 0.0)
    {
        g.setColour (P.textDim);
        g.setFont (F.regular (13.0f));
        g.drawText ("Open a file, or drop a WAV / AIFF / FLAC file here", r, juce::Justification::centred);
        return;
    }

    // ruler
    {
        const double pxPerSec = a.getWidth() / viewLen;
        double step = 0.001;
        for (double s : { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 1800.0, 3600.0 })
            if (s * pxPerSec >= 80.0) { step = s; break; }
        g.setFont (F.regular (10.0f));
        for (double t = std::ceil (viewStart / step) * step; t <= viewStart + viewLen; t += step)
        {
            const float x = xForTime (t);
            g.setColour (P.grid);
            g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            g.setColour (P.textDim);
            g.drawText (shortTime (t, step), juce::Rectangle<float> (x + 3, r.getY() + 2, 70, 12), juce::Justification::centredLeft);
        }
    }

    const int nCh = juce::jmax (1, proc.thumbnail.getNumChannels());
    const float chH = a.getHeight() / (float) nCh;
    for (int c = 0; c < nCh; ++c)
    {
        auto lane = juce::Rectangle<float> (a.getX(), a.getY() + c * chH, a.getWidth(), chH);
        g.setColour (P.grid);
        g.drawHorizontalLine ((int) lane.getCentreY(), lane.getX(), lane.getRight());
        g.setColour (P.accent.withAlpha (0.85f));
        proc.thumbnail.drawChannel (g, lane.reduced (0, 2).toNearestInt(), viewStart, viewStart + viewLen, c, 1.0f);
    }

    // line-up tone markers
    for (int i = 0; i < (int) markers.size(); ++i)
    {
        const auto& m = markers[(size_t) i];
        if (m.start + m.duration < viewStart || m.start > viewStart + viewLen) continue;
        const float x0 = juce::jmax (a.getX(), xForTime (m.start)), x1 = juce::jmin (a.getRight(), xForTime (m.start + m.duration));
        const bool sel = i == selectedMarker;
        const auto col = m.dolby ? P.error : P.accent;
        g.setColour (col.withAlpha (sel ? 0.20f : (m.dim ? 0.05f : 0.10f)));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0, a.getY(), x1, a.getBottom()));
        g.setColour (col.withAlpha (sel ? 1.0f : 0.7f));
        g.fillRect (x0, a.getY(), 1.5f, a.getHeight());
        auto tag = juce::Rectangle<float>::leftTopRightBottom (x0, a.getY() + 1.0f, juce::jmax (x0 + 4.0f, x1), a.getY() + 15.0f);
        g.setColour (col.withAlpha (sel ? 0.95f : 0.55f));
        g.fillRect (tag);
        if (tag.getWidth() > 18.0f)
        {
            g.setColour (sel ? P.graphBg : P.text);
            g.setFont (F.semibold (10.5f));
            g.drawFittedText (m.label, tag.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);
        }
    }

    // playhead
    const double t = proc.transport.getCurrentPosition();
    if (t >= viewStart && t <= viewStart + viewLen)
    {
        const float x = xForTime (t);
        g.setColour (P.text.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), a.getY(), x, a.getBottom()));
        g.setColour (P.curveIdeal);
        g.fillRect (x - 0.75f, r.getY() + 1.0f, 1.5f, r.getHeight() - 2.0f);
    }
}

void WaveformView::showRange (double t0, double t1)
{
    const double len = proc.thumbnail.getTotalLength();
    if (len <= 0.0) return;
    const double span = juce::jmax (0.05, t1 - t0);
    if (t0 < viewStart || t1 > viewStart + viewLen || viewLen > span * 6.0)
    {
        viewLen = juce::jlimit (0.05, len, span * 1.4);
        viewStart = juce::jlimit (0.0, juce::jmax (0.0, len - viewLen), t0 - span * 0.2);
    }
    repaint();
}

int WaveformView::markerAt (juce::Point<float> p) const
{
    if (p.y > waveArea().getY() + 16.0f) return -1; // label strip only
    for (int i = (int) markers.size() - 1; i >= 0; --i)
    {
        const auto& m = markers[(size_t) i];
        if (p.x >= xForTime (m.start) - 2.0f && p.x <= xForTime (m.start + m.duration) + 2.0f) return i;
    }
    return -1;
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    const int m = markerAt (e.position);
    if (m >= 0)
    {
        if (onMarkerClicked) onMarkerClicked (m);
        proc.transport.setPosition (markers[(size_t) m].start);
        repaint();
        return;
    }
    mouseDrag (e);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    const double len = proc.thumbnail.getTotalLength();
    if (len <= 0.0) return;
    proc.transport.setPosition (juce::jlimit (0.0, len, timeForX (e.position.x)));
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double len = proc.thumbnail.getTotalLength();
    if (len <= 0.0) return;
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        viewStart = juce::jlimit (0.0, juce::jmax (0.0, len - viewLen), viewStart - d * viewLen * 0.5);
    }
    else
    {
        const double anchor = timeForX (e.position.x);
        const double factor = w.deltaY > 0 ? 0.8 : 1.25;
        viewLen = juce::jlimit (0.005, len, viewLen * factor);
        viewStart = juce::jlimit (0.0, juce::jmax (0.0, len - viewLen), anchor - (anchor - viewStart) * factor);
    }
    repaint();
}

// ------------------------------------------------------------ FilePanel
FilePanel::FilePanel (QualiaLookAndFeel& l, QualiaEQProcessor& p, juce::PropertiesFile* pf)
    : laf (l), proc (p), props (pf), wave (l, p)
{
    setWantsKeyboardFocus (true);

    for (auto* b : { &openButton, &startButton, &playButton, &stopButton, &loopButton })
        addAndMakeVisible (*b);
    addAndMakeVisible (tonesButton);
    tonesButton.setClickingTogglesState (false);
    tonesButton.setTooltip ("Find the line-up tones at the head of the file (tones, sweeps, Dolby tones),\n"
                            "measure them and suggest the replay EQ correction.");
    tonesButton.onClick = [this] { if (onTonesClicked) onTonesClicked(); };
    for (auto* b : { &fitButton, &followButton, &liveButton, &fileButton, &prefixButton, &suffixButton, &folderButton,
                     &processButton, &revealButton })
        addAndMakeVisible (*b);
    addAndMakeVisible (wave);

    openButton.setTooltip ("Open an audio file (Ctrl+O). WAV / AIFF / FLAC, any sample rate and resolution.");
    startButton.setTooltip ("Back to start (Home)");
    playButton.setTooltip ("Play / pause (Space)");
    stopButton.setTooltip ("Stop and return to start");
    loopButton.setTooltip ("Loop playback");
    fitButton.setTooltip ("Show the whole file. Mouse wheel zooms, Shift+wheel scrolls, click/drag to locate.");
    followButton.setTooltip ("Keep the playhead in view");
    liveButton.setTooltip ("Process the live audio input");
    fileButton.setTooltip ("Play the loaded file through the filter");

    openButton.onClick = [this] { openDialog(); };
    startButton.onClick = [this] { rewind(); };
    playButton.onClick = [this] { togglePlay(); };
    stopButton.onClick = [this] { stop(); };
    loopButton.setClickingTogglesState (true);
    loopButton.onClick = [this] { proc.setLooping (loopButton.getToggleState()); };
    fitButton.onClick = [this] { wave.fit(); };
    followButton.setClickingTogglesState (true);
    followButton.setToggleState (true, juce::dontSendNotification);
    liveButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    fileButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    liveButton.onClick = [this] { setSource (false); };

    listenLabel.setText ("LISTEN", juce::dontSendNotification);
    listenLabel.setFont (Fonts::get().semibold (10.5f));
    listenLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (listenLabel);
    listenSt.setConnectedEdges (juce::Button::ConnectedOnRight);
    listenL.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    listenR.setConnectedEdges (juce::Button::ConnectedOnLeft);
    listenSt.setTooltip ("Listen in stereo");
    listenSt.setTooltip ("Listen in stereo (press L or R again to return)");
    listenL.setTooltip ("[L] Listen to the LEFT channel only, on both speakers (e.g. track 1 of a 4-track consumer tape).\n"
                        "Monitoring only: processing, meters, analyser and processed files stay stereo.");
    listenR.setTooltip ("[R] Listen to the RIGHT channel only, on both speakers (e.g. track 3 of a 4-track consumer tape).\n"
                        "Monitoring only: processing, meters, analyser and processed files stay stereo.");
    for (int i = 0; i < 3; ++i)
    {
        auto* b = i == 0 ? &listenSt : (i == 1 ? &listenL : &listenR);
        b->onClick = [this, i] { setListen (i); };
        addAndMakeVisible (*b);
    }
    setListen (proc.listenMode.load());
    fileButton.onClick = [this] { setSource (true); };

    fileName.setFont (Fonts::get().semibold (13.5f));
    fileInfo.setFont (Fonts::get().regular (11.5f));
    fileName.setMinimumHorizontalScale (1.0f);
    fileInfo.setMinimumHorizontalScale (1.0f);
    clock.setText (clockText (0));
    addAndMakeVisible (clock);
    for (auto* lab : { &fileName, &fileInfo, &nameLabel, &preview, &status })
        addAndMakeVisible (*lab);

    // naming + output
    nameLabel.setText ("Output name", juce::dontSendNotification);
    nameLabel.setFont (Fonts::get().regular (12.0f));
    prefixButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    suffixButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    prefixButton.onClick = [this] { prefixButton.setToggleState (true, juce::dontSendNotification); suffixButton.setToggleState (false, juce::dontSendNotification); saveOptions(); };
    suffixButton.onClick = [this] { suffixButton.setToggleState (true, juce::dontSendNotification); prefixButton.setToggleState (false, juce::dontSendNotification); saveOptions(); };
    tagText.setFont (Fonts::get().regular (13.0f));
    tagText.setIndents (6, 4);
    tagText.setInputRestrictions (32);
    tagText.setTooltip ("Free text added to the name (e.g. QEQ, your job number). Leave empty to omit.");
    tagText.onTextChange = [this] { saveOptions(); };
    addAndMakeVisible (tagText);
    addCurves.setTooltip ("Add the operation and curves, e.g. dec-CDemph5015 or RIAA-to-Columbia78");
    addExtras.setTooltip ("Add the channel mode (if not Stereo) and output gain (if not 0 dB)");
    writeBwf.setTooltip ("Write the processing (curves, time constants, infrasonic limit, channel mode, gain,\n"
                         "QualiaEQ version) as a new line in the output file's BWF coding history.\n"
                         "The source file's own BWF metadata is always kept.");
    writeBwf.onClick = [this] { saveOptions(); };
    addAndMakeVisible (writeBwf);
    addCurves.onClick = [this] { saveOptions(); };
    addExtras.onClick = [this] { saveOptions(); };
    addAndMakeVisible (addCurves);
    addAndMakeVisible (addExtras);
    preview.setFont (Fonts::get().semibold (12.0f));
    preview.setMinimumHorizontalScale (1.0f);
    preview.setTooltip ("Resulting file name");

    formatBox.addItem ("Same as source", 1);
    formatBox.addItem ("16-bit (dithered)", 2);
    formatBox.addItem ("24-bit (dithered)", 3);
    formatBox.addItem ("32-bit float", 4);
    formatBox.setTooltip ("Output resolution. Integer formats get TPDF dither. The sample rate always stays the file's own.");
    formatBox.onChange = [this] { saveOptions(); };
    addAndMakeVisible (formatBox);

    folderButton.setTooltip ("Output folder. Click to choose; right-click to go back to the source file's folder.");
    folderButton.onClick = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isPopupMenu()) { customFolder = juce::File(); saveOptions(); return; }
        chooser = std::make_unique<juce::FileChooser> ("Output folder", customFolder.exists() ? customFolder : proc.loadedFile.getParentDirectory());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().isDirectory()) { customFolder = fc.getResult(); saveOptions(); }
        });
    };
    processButton.getProperties().set ("accentFill", true);
    processButton.setTooltip ("Render the whole file offline at its own sample rate with the current settings (Ctrl+Enter)");
    processButton.onClick = [this]
    {
        if (renderer != nullptr) { renderer->signalThreadShouldExit(); return; }
        startRender();
    };
    revealButton.setTooltip ("Show the last processed file in Explorer");
    revealButton.onClick = [this] { if (lastOutput.existsAsFile()) lastOutput.revealToUser(); };
    revealButton.setEnabled (false);
    addAndMakeVisible (progress);
    progress.setPercentageDisplay (true);
    status.setFont (Fonts::get().regular (11.5f));
    status.setMinimumHorizontalScale (1.0f);

    // restore options
    if (props != nullptr)
    {
        const bool sfx = props->getBoolValue ("nameSuffix", true);
        suffixButton.setToggleState (sfx, juce::dontSendNotification);
        prefixButton.setToggleState (! sfx, juce::dontSendNotification);
        tagText.setText (props->getValue ("nameText", "QEQ"), false);
        addCurves.setToggleState (props->getBoolValue ("nameCurves", true), juce::dontSendNotification);
        addExtras.setToggleState (props->getBoolValue ("nameExtras", true), juce::dontSendNotification);
        formatBox.setSelectedId (props->getIntValue ("outFormat", 1), juce::dontSendNotification);
        writeBwf.setToggleState (props->getBoolValue ("bwfHistory", true), juce::dontSendNotification);
        customFolder = juce::File (props->getValue ("outFolder", {}));
    }
    else
    {
        suffixButton.setToggleState (true, juce::dontSendNotification);
        tagText.setText ("QEQ", false);
        addCurves.setToggleState (true, juce::dontSendNotification);
        addExtras.setToggleState (true, juce::dontSendNotification);
        formatBox.setSelectedId (1, juce::dontSendNotification);
        writeBwf.setToggleState (true, juce::dontSendNotification);
    }

    if (proc.loadedFile.existsAsFile())
    {
        info = probeFile (proc.formatManager, proc.loadedFile);
        wave.fit();
    }
    setSource (proc.useFileSource.load());
    applyPalette();
    updatePreview();
}

FilePanel::~FilePanel()
{
    if (renderer) renderer->stopThread (10000);
}

void FilePanel::applyPalette()
{
    const auto& P = laf.pal();
    fileInfo.setColour (juce::Label::textColourId, P.textDim);
    nameLabel.setColour (juce::Label::textColourId, P.textDim);
    listenLabel.setColour (juce::Label::textColourId, P.textDim);
    preview.setColour (juce::Label::textColourId, P.accentText);
    clock.repaint();
    fileName.setColour (juce::Label::textColourId, P.text);
    status.setColour (juce::Label::textColourId, P.textDim);
    progress.setColour (juce::ProgressBar::foregroundColourId, P.accent);
    progress.setColour (juce::ProgressBar::backgroundColourId, P.graphBg);
    tagText.setColour (juce::TextEditor::textColourId, P.text);
    tagText.applyColourToAllText (P.text, true);
    repaint();
}

NamingOptions FilePanel::naming() const
{
    NamingOptions o;
    o.suffix = suffixButton.getToggleState();
    o.text = tagText.getText();
    o.addCurves = addCurves.getToggleState();
    o.addExtras = addExtras.getToggleState();
    return o;
}

juce::File FilePanel::outputFolder() const
{
    if (customFolder.isDirectory()) return customFolder;
    return proc.loadedFile.getParentDirectory();
}

void FilePanel::saveOptions()
{
    if (props != nullptr)
    {
        props->setValue ("nameSuffix", suffixButton.getToggleState());
        props->setValue ("nameText", tagText.getText());
        props->setValue ("nameCurves", addCurves.getToggleState());
        props->setValue ("nameExtras", addExtras.getToggleState());
        props->setValue ("outFormat", formatBox.getSelectedId());
        props->setValue ("bwfHistory", writeBwf.getToggleState());
        props->setValue ("outFolder", customFolder.getFullPathName());
        props->saveIfNeeded();
    }
    lastPreviewKey.clear();
    updatePreview();
}

void FilePanel::updatePreview()
{
    const auto s = proc.currentSettings();
    RenderSettings rs { s.applied, s.wanted, s.infrasonicHz, s.gainDb, s.mode };
    const auto src = proc.loadedFile.existsAsFile() ? proc.loadedFile : juce::File::getCurrentWorkingDirectory().getChildFile ("Source.wav");
    const auto name = buildOutputName (src, naming(), rs);
    const auto folder = customFolder.isDirectory() ? customFolder.getFileName() : juce::String ("source folder");
    const auto key = name + "|" + folder;
    if (key == lastPreviewKey) return;
    lastPreviewKey = key;
    preview.setText (name, juce::dontSendNotification);
    folderButton.setButtonText (customFolder.isDirectory() ? "TO: " + customFolder.getFileName() : "TO: SOURCE FOLDER");
}

void FilePanel::openDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Open audio file", proc.loadedFile.existsAsFile() ? proc.loadedFile.getParentDirectory() : juce::File(),
                                                   proc.formatManager.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) load (fc.getResult()); });
}

void FilePanel::filesDropped (const juce::StringArray& files, int, int)
{
    if (! files.isEmpty()) load (juce::File (files[0]));
}

void FilePanel::load (const juce::File& f)
{
    juce::String err;
    info = probeFile (proc.formatManager, f);
    if (! info.ok || ! proc.loadFile (f, err))
    {
        status.setText (err.isNotEmpty() ? err : info.error, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, laf.pal().warn);
        return;
    }
    proc.setLooping (loopButton.getToggleState());
    setSource (true);
    wave.fit();
    status.setText ({}, juce::dontSendNotification);
    lastPreviewKey.clear();
    updatePreview();
    wave.setMarkers ({}, -1);
    if (onFileLoaded) onFileLoaded();
    repaint();
}

void FilePanel::setSource (bool file)
{
    if (file && ! proc.loadedFile.existsAsFile()) file = false;
    if (! file) proc.transport.stop();
    proc.useFileSource = file;
    fileButton.setToggleState (file, juce::dontSendNotification);
    liveButton.setToggleState (! file, juce::dontSendNotification);
    for (auto* b : { &startButton, &playButton, &stopButton, &loopButton })
        b->setEnabled (file);
}

void FilePanel::setListen (int mode)
{
    proc.listenMode = mode;
    listenSt.setToggleState (mode == 0, juce::dontSendNotification);
    listenL.setToggleState (mode == 1, juce::dontSendNotification);
    listenR.setToggleState (mode == 2, juce::dontSendNotification);
    // single-channel listening is shown in the warning colour so it is not forgotten
    listenL.getProperties().set ("warn", mode == 1);
    listenR.getProperties().set ("warn", mode == 2);
    listenL.repaint();
    listenR.repaint();
}

void FilePanel::togglePlay()
{
    if (! proc.loadedFile.existsAsFile()) { openDialog(); return; }
    setSource (true);
    if (proc.transport.isPlaying()) proc.transport.stop();
    else
    {
        if (proc.transport.getCurrentPosition() >= proc.transport.getLengthInSeconds() - 0.001)
            proc.transport.setPosition (0.0);
        proc.transport.start();
    }
}

void FilePanel::stop()
{
    proc.transport.stop();
    proc.transport.setPosition (0.0);
}

void FilePanel::rewind() { proc.transport.setPosition (0.0); }

bool FilePanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (k == juce::KeyPress::homeKey) { rewind(); return true; }
    if (k.getTextCharacter() == 'l' || k.getTextCharacter() == 'L') { setListen (proc.listenMode.load() == 1 ? 0 : 1); return true; }
    if (k.getTextCharacter() == 'r' || k.getTextCharacter() == 'R') { setListen (proc.listenMode.load() == 2 ? 0 : 2); return true; }
    if (k == juce::KeyPress ('o', juce::ModifierKeys::commandModifier, 0)) { openDialog(); return true; }
    if (k == juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0)) { if (! renderer) startRender(); return true; }
    return false;
}

void FilePanel::startRender()
{
    if (! proc.loadedFile.existsAsFile()) { openDialog(); return; }
    const auto s = proc.currentSettings();
    RenderSettings rs { s.applied, s.wanted, s.infrasonicHz, s.gainDb, s.mode, writeBwf.getToggleState() };
    auto folder = outputFolder();
    if (! folder.isDirectory() || ! folder.hasWriteAccess())
    {
        status.setText ("Output folder is not writable: " + folder.getFullPathName(), juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, laf.pal().warn);
        return;
    }
    const auto out = uniqueOutputFile (folder, buildOutputName (proc.loadedFile, naming(), rs));
    renderer = std::make_unique<OfflineRenderer> (proc.loadedFile, out, rs, (OutFormat) (formatBox.getSelectedId() - 1));
    renderer->startThread (juce::Thread::Priority::normal);
    processButton.setButtonText ("CANCEL");
    status.setColour (juce::Label::textColourId, laf.pal().textDim);
    status.setText ("Processing at " + juce::String (info.sampleRate / 1000.0, 1) + " kHz -> " + out.getFileName(), juce::dontSendNotification);
    if (proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f)
    {
        status.setColour (juce::Label::textColourId, laf.pal().warn);
        status.setText ("Note: BYPASS only affects monitoring - the file is processed with the selected curves. -> " + out.getFileName(),
                        juce::dontSendNotification);
    }
}

void FilePanel::tick()
{
    // transport display
    const bool playing = proc.transport.isPlaying();
    playButton.setIcon (playing ? IconButton::Icon::Pause : IconButton::Icon::Play);
    playButton.setButtonText (playing ? "PAUSE" : "PLAY");
    playButton.setToggleState (playing, juce::dontSendNotification);
    clock.setText (clockText (proc.transport.getCurrentPosition()));
    wave.tick (followButton.getToggleState());

    const auto oldName = fileName.getText();
    if (info.ok)
    {
        fileName.setText (proc.loadedFile.getFileName(), juce::dontSendNotification);
        const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
        juce::String t = juce::String (info.sampleRate / 1000.0, info.sampleRate == std::floor (info.sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz"
                       + dot + (info.isFloat ? juce::String (info.bits) + "-bit float" : juce::String (info.bits) + "-bit")
                       + dot + (info.channels == 1 ? juce::String ("mono") : info.channels == 2 ? juce::String ("stereo") : juce::String (info.channels) + " ch")
                       + dot + clockText ((double) info.lengthSamples / info.sampleRate);
        const double devRate = proc.getCurrentSampleRate();
        if (std::abs (devRate - info.sampleRate) > 0.5)
            t << dot << "plays resampled to " << juce::String (devRate / 1000.0, 1) << " kHz";
        fileInfo.setText (t, juce::dontSendNotification);
    }
    else
    {
        fileName.setText ("No file loaded", juce::dontSendNotification);
        fileInfo.setText ("Live input is processed. Open a file to play and process it offline.", juce::dontSendNotification);
    }
    if (fileName.getText() != oldName) resized();

    updatePreview();

    // offline render progress
    if (renderer != nullptr)
    {
        progressValue = renderer->progress.load();
        if (renderer->finished.load())
        {
            renderer->stopThread (2000);
            const auto& P = laf.pal();
            if (renderer->ok)
            {
                lastOutput = renderer->outputFile;
                revealButton.setEnabled (true);
                const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");
                juce::String t = renderer->message + dot + (renderer->outFloat ? juce::String ("32-bit float") : juce::String (renderer->outBits) + "-bit")
                               + dot + "peak " + juce::String (renderer->peakDb, 2) + " dBFS" + dot + juce::String (renderer->elapsedSeconds, 1) + " s";
                bool warn = false;
                if (renderer->clippedSamples > 0) { t << dot << juce::String (renderer->clippedSamples) << " samples clipped - lower the gain or use 32-bit float"; warn = true; }
                else if (renderer->outFloat && renderer->peakDb > 0.0) { t << dot << "peaks above 0 dBFS (kept, float)"; warn = true; }
                status.setColour (juce::Label::textColourId, warn ? P.warn : P.accentText);
                status.setText (t, juce::dontSendNotification);
            }
            else
            {
                status.setColour (juce::Label::textColourId, renderer->message == "Cancelled." ? P.textDim : P.warn);
                status.setText (renderer->message, juce::dontSendNotification);
                progressValue = 0.0;
            }
            renderer.reset();
            processButton.setButtonText ("PROCESS FILE");
        }
    }
}

void FilePanel::paint (juce::Graphics& g)
{
    const auto& P = laf.pal();
    auto r = getLocalBounds().toFloat();
    g.setColour (P.panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (P.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    // section titles
    g.setColour (P.accent);
    g.fillRoundedRectangle (14.0f, 13.0f, 3.0f, 11.0f, 1.5f);
    g.setColour (P.textDim);
    g.setFont (Fonts::get().semibold (11.5f));
    g.drawText ("FILE", juce::Rectangle<int> (23, 10, 60, 17), juce::Justification::centredLeft);
    g.setColour (P.panelEdge);
    g.drawHorizontalLine (getHeight() - 74, 12.0f, (float) getWidth() - 12.0f);
}

void FilePanel::resized()
{
    auto r = getLocalBounds().reduced (12, 8);

    // row 1: file + transport
    auto row = r.removeFromTop (30).withTrimmedLeft (50);
    openButton.setBounds (row.removeFromLeft (86));
    row.removeFromLeft (6);
    tonesButton.setBounds (row.removeFromLeft (70));
    row.removeFromLeft (10);
    auto right = row.removeFromRight (826);
    {
        auto rr = right;
        fileButton.setBounds (rr.removeFromRight (56));
        liveButton.setBounds (rr.removeFromRight (70));
        rr.removeFromRight (14);
        listenR.setBounds (rr.removeFromRight (30));
        listenL.setBounds (rr.removeFromRight (30));
        listenSt.setBounds (rr.removeFromRight (34));
        listenLabel.setBounds (rr.removeFromRight (50));
        rr.removeFromRight (10);
        followButton.setBounds (rr.removeFromRight (72));
        rr.removeFromRight (4);
        fitButton.setBounds (rr.removeFromRight (44));
        rr.removeFromRight (10);
        clock.setBounds (rr.removeFromRight (140));
        rr.removeFromRight (6);
        loopButton.setBounds (rr.removeFromRight (70));
        rr.removeFromRight (4);
        stopButton.setBounds (rr.removeFromRight (34));
        rr.removeFromRight (4);
        playButton.setBounds (rr.removeFromRight (86));
        rr.removeFromRight (4);
        startButton.setBounds (rr.removeFromRight (34));
    }
    // file name and details on their own line, full width, so they never have to shrink
    r.removeFromTop (6);
    {
        auto line = r.removeFromTop (18).withTrimmedLeft (50);
        const int nameW = juce::jmin (line.getWidth() / 2, juce::roundToInt (juce::GlyphArrangement::getStringWidth (fileName.getFont(), fileName.getText())) + 14);
        fileName.setBounds (line.removeFromLeft (nameW));
        fileInfo.setBounds (line);
    }

    r.removeFromTop (6);
    // bottom: output controls + result line
    auto resultRow = r.removeFromBottom (18);
    r.removeFromBottom (4);
    auto bottom = r.removeFromBottom (30);
    r.removeFromBottom (14);
    wave.setBounds (r);

    nameLabel.setBounds (bottom.removeFromLeft (82));
    prefixButton.setBounds (bottom.removeFromLeft (62).reduced (0, 2));
    suffixButton.setBounds (bottom.removeFromLeft (62).reduced (0, 2));
    bottom.removeFromLeft (8);
    tagText.setBounds (bottom.removeFromLeft (100).reduced (0, 2));
    bottom.removeFromLeft (10);
    addCurves.setBounds (bottom.removeFromLeft (76));
    addExtras.setBounds (bottom.removeFromLeft (100));
    bottom.removeFromLeft (6);
    writeBwf.setBounds (bottom.removeFromLeft (106));

    processButton.setBounds (bottom.removeFromRight (130));
    bottom.removeFromRight (6);
    revealButton.setBounds (bottom.removeFromRight (58).reduced (0, 2));
    bottom.removeFromRight (8);
    folderButton.setBounds (bottom.removeFromRight (170).reduced (0, 2));
    bottom.removeFromRight (6);
    formatBox.setBounds (bottom.removeFromRight (160).reduced (0, 2));

    // progress bar spans the format / folder / show / process boxes above it
    progress.setBounds (resultRow.withLeft (formatBox.getX()).withRight (processButton.getRight()).reduced (0, 2));
    resultRow.setRight (formatBox.getX() - 10);
    resultRow.removeFromLeft (82);
    preview.setBounds (resultRow.removeFromLeft (juce::jmax (resultRow.getWidth() / 2, writeBwf.getRight() - resultRow.getX())));
    resultRow.removeFromLeft (10);
    status.setBounds (resultRow);
}
}
