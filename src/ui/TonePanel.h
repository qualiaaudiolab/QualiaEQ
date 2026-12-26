// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - standalone line-up tone analysis: detection table, "should be" levels,
// suggested EQ corrections.
#pragma once
#include <JuceHeader.h>
#include "Theme.h"
#include "FilePanel.h"
#include "../PluginProcessor.h"
#include "../analysis/ToneAnalysis.h"

namespace qeq::ui
{
struct ToneRow
{
    ToneEvent ev;
    bool use = false;
    double shouldBe = 0.0; // dB relative to the reference tone
};

struct ToneAnalysisResult
{
    std::vector<ToneEvent> events;
    std::vector<std::string> warnings;
    int numChannels = 0, fileChannels = 0;
    double sampleRate = 0, analysedSeconds = 0;
    juce::String error;
};

// Reads the head of the file on a background thread and runs ToneAnalyzer over it.
class ToneJob : public juce::Thread
{
public:
    ToneJob (juce::AudioFormatManager& fm, juce::File f, double seconds)
        : juce::Thread ("QualiaEQ tones"), formats (fm), file (std::move (f)), maxSeconds (seconds) {}
    ~ToneJob() override { stopThread (4000); }
    void run() override;
    std::atomic<double> progress { 0.0 };
    std::atomic<bool> done { false };
    ToneAnalysisResult result;

private:
    juce::AudioFormatManager& formats;
    juce::File file;
    double maxSeconds;
};

ToneAnalysisResult analyseFileNow (juce::AudioFormatManager&, const juce::File&, double seconds,
                                   std::function<bool (double)> progress = {});

class TonePanel : public juce::Component,
                  private juce::TableListBoxModel,
                  private juce::Timer
{
public:
    TonePanel (QualiaLookAndFeel&, QualiaEQProcessor&, FilePanel&, juce::PropertiesFile*);
    ~TonePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void applyPalette();

    void open();
    void close();
    void fileChanged();
    void startAnalysis();
    void setResult (ToneAnalysisResult); // also used by the snapshot tool

    std::function<void()> onClose;
    std::function<void()> onCustomApplied;

private:
    // table
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int col, int w, int h, bool selected) override;
    juce::Component* refreshComponentForCell (int row, int col, bool selected, juce::Component* existing) override;
    void cellClicked (int row, int col, const juce::MouseEvent&) override;
    void selectedRowsChanged (int lastRow) override;
    struct SuggestionModel : public juce::ListBoxModel
    {
        explicit SuggestionModel (TonePanel& p) : owner (p) {}
        int getNumRows() override { return (int) owner.suggestionMap.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override { owner.paintSuggestion (row, g, w, h, sel); }
        void selectedRowsChanged (int row) override { if (row >= 0) owner.selectedSuggestion = row; owner.table.repaint(); owner.updateApply(); }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { owner.applySelected(); }
        TonePanel& owner;
    };
    void paintSuggestion (int row, juce::Graphics&, int w, int h, bool selected);
    void updateApply();

    void timerCallback() override;
    void recompute();
    void updateMarkers();
    void selectEvent (int row, bool seek);
    void applySelected();
    void setOthers (double db);
    void saveOptions();
    double measured (const ToneEvent&) const;
    bool usable (int row) const;

    QualiaLookAndFeel& laf;
    QualiaEQProcessor& proc;
    FilePanel& filePanel;
    juce::PropertiesFile* props;

    juce::Label title, status, notes, fitLabel, familyLabel, speedLabel, othersLabel, suggLabel, rangeLabel;
    juce::ComboBox rangeBox, familyBox, speedBox;
    juce::TextButton analyseButton { "ANALYSE" }, closeButton { "CLOSE" }, applyButton { "APPLY" };
    juce::TextButton fitAvg { "L+R" }, fitL { "L" }, fitR { "R" };
    juce::TextButton others0 { "0 dB" }, othersM10 { "-10 dB" }, othersM20 { "-20 dB" };
    juce::ToggleButton keepApplied { "Keep replay EQ as set in \"Already decoded with\"" };
    double progressValue = 0.0;
    juce::ProgressBar progress { progressValue };

    juce::TableListBox table;
    SuggestionModel suggestionModel { *this };
    juce::ListBox suggestions;

    std::vector<ToneRow> rows;
    ToneAnalysisResult result;
    int refRow = -1;
    int fitChannel = 0; // 0 = L+R, 1 = L, 2 = R
    InferenceResult inference;
    std::vector<int> toneIndex;      // measurement index -> row
    std::vector<int> suggestionMap;  // list row -> -1 custom, else index into inference.standards
    int selectedSuggestion = 0;
    juce::File analysedFile;
    juce::String baseNotes;
    std::unique_ptr<ToneJob> job;

    friend struct ShouldBeCell;
};
}
