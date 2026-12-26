// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - standalone file panel: player, waveform, offline processing
#pragma once
#include <JuceHeader.h>
#include "Theme.h"
#include "../PluginProcessor.h"
#include "../OfflineRender.h"

namespace qeq::ui
{
class IconButton : public juce::TextButton
{
public:
    enum class Icon { None, Start, Play, Pause, Stop, Loop, Open };
    IconButton (const juce::String& text, Icon i) : juce::TextButton (text), icon (i) {}
    void setIcon (Icon i) { icon = i; repaint(); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    Icon icon;
};

// Clock with fixed-width character cells: digits never move, whatever the font.
class ClockDisplay : public juce::Component
{
public:
    explicit ClockDisplay (QualiaLookAndFeel& l) : laf (l) {}
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    QualiaLookAndFeel& laf;
    juce::String text;
};

struct WaveMarker
{
    double start = 0, duration = 0;
    juce::String label;
    bool dolby = false;
    bool dim = false; // not used for the EQ fit
};

class WaveformView : public juce::Component, private juce::ChangeListener
{
public:
    void setMarkers (std::vector<WaveMarker> m, int selected) { markers = std::move (m); selectedMarker = selected; repaint(); }
    void setSelectedMarker (int i) { selectedMarker = i; repaint(); }
    void showRange (double t0, double t1); // zoom so [t0, t1] fills most of the view
    std::function<void (int)> onMarkerClicked;
    WaveformView (QualiaLookAndFeel&, QualiaEQProcessor&);
    ~WaveformView() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void fit();
    void tick (bool follow);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    double timeForX (float x) const;
    float xForTime (double t) const;
    juce::Rectangle<float> waveArea() const;
    QualiaLookAndFeel& laf;
    QualiaEQProcessor& proc;
    double viewStart = 0.0, viewLen = 1.0;
    double lastPlayhead = -1.0;
    std::vector<WaveMarker> markers;
    int selectedMarker = -1;
    int markerAt (juce::Point<float>) const;
};

class FilePanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    FilePanel (QualiaLookAndFeel&, QualiaEQProcessor&, juce::PropertiesFile*);
    ~FilePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick(); // ~30 Hz from the editor
    bool keyPressed (const juce::KeyPress&) override;
    void applyPalette();

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override;

    WaveformView& waveform() { return wave; }
    std::function<void()> onTonesClicked;
    std::function<void()> onFileLoaded;
    void setTonesOpen (bool open) { tonesButton.setToggleState (open, juce::dontSendNotification); }

private:
    void openDialog();
    void load (const juce::File&);
    void togglePlay();
    void stop();
    void rewind();
    void setSource (bool file);
    void startRender();
    void updatePreview();
    void saveOptions();
    NamingOptions naming() const;
    juce::File outputFolder() const;

    QualiaLookAndFeel& laf;
    QualiaEQProcessor& proc;
    juce::PropertiesFile* props;

    juce::TextButton tonesButton { "TONES" };
    IconButton openButton { "OPEN", IconButton::Icon::Open },
               startButton { "", IconButton::Icon::Start },
               playButton { "PLAY", IconButton::Icon::Play },
               stopButton { "", IconButton::Icon::Stop },
               loopButton { "LOOP", IconButton::Icon::Loop };
    juce::TextButton fitButton { "FIT" }, followButton { "FOLLOW" }, liveButton { "LIVE IN" }, fileButton { "FILE" };
    juce::TextButton listenSt { "ST" }, listenL { "L" }, listenR { "R" };
    juce::Label listenLabel;
    void setListen (int mode);
    juce::Label fileName, fileInfo;
    ClockDisplay clock { laf };
    WaveformView wave;

    juce::Label nameLabel, preview, status;
    juce::TextButton prefixButton { "PREFIX" }, suffixButton { "SUFFIX" };
    juce::TextEditor tagText;
    juce::ToggleButton addCurves { "Curves" }, addExtras { "Mode/gain" }, writeBwf { "BWF history" };
    juce::ComboBox formatBox;
    juce::TextButton folderButton, processButton { "PROCESS FILE" }, revealButton { "SHOW" };
    double progressValue = 0.0;
    juce::ProgressBar progress { progressValue };

    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<OfflineRenderer> renderer;
    juce::File customFolder;
    juce::File lastOutput;
    SourceInfo info;
    juce::String lastPreviewKey;
};
}
