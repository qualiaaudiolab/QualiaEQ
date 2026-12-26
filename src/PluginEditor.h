// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - editor
#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ui/Theme.h"
#include "ui/ResponseDisplay.h"
#include "ui/FilePanel.h"
#include "ui/TonePanel.h"

namespace qeq
{
namespace ui
{
    class Card : public juce::Component
    {
    public:
        Card (QualiaLookAndFeel& l, juce::String t) : laf (l), title (std::move (t)) {}
        void paint (juce::Graphics&) override;
        juce::Rectangle<int> content() const { return getLocalBounds().reduced (14, 0).withTrimmedTop (32).withTrimmedBottom (12); }
        QualiaLookAndFeel& laf;
        juce::String title;
    };

    class MeterColumn : public juce::Component
    {
    public:
        explicit MeterColumn (QualiaLookAndFeel& l) : laf (l) {}
        void update (QualiaEQProcessor& p);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { holdIn = holdOut = -120.0f; }

    private:
        QualiaLookAndFeel& laf;
        float lvIn[2] { -120, -120 }, lvOut[2] { -120, -120 };
        float holdIn = -120.0f, holdOut = -120.0f;
        int channels = 2;
    };

    class NetTable : public juce::Component
    {
    public:
        explicit NetTable (QualiaLookAndFeel& l) : laf (l) {}
        void setSnapshot (std::shared_ptr<const DesignSnapshot> s) { snap = std::move (s); repaint(); }
        void paint (juce::Graphics&) override;
    private:
        QualiaLookAndFeel& laf;
        std::shared_ptr<const DesignSnapshot> snap;
    };

    class CustomEditor : public juce::Component
    {
    public:
        CustomEditor (QualiaLookAndFeel&, QualiaEQProcessor&);
        void resized() override;
        void paint (juce::Graphics&) override;
        void refreshFromProcessor();
        void applyPalette();

    private:
        struct Row
        {
            juce::ToggleButton on;
            juce::ComboBox type;
            juce::TextEditor us, hz;
        };
        void push();
        void editorChanged (int row, bool fromHz);
        QualiaLookAndFeel& laf;
        QualiaEQProcessor& proc;
        std::array<Row, 8> rows;
        juce::ComboBox ref;
        juce::Label refLabel;
        bool updating = false;
    };
}

namespace ui
{
    // Transparent clickable area (logo/title -> About)
    class HeaderLink : public juce::Button
    {
    public:
        HeaderLink() : juce::Button ("About") { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paintButton (juce::Graphics&, bool, bool) override {}
    };

    class AboutOverlay : public juce::Component
    {
    public:
        explicit AboutOverlay (QualiaLookAndFeel&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent& e) override { if (! card().contains (e.position)) setVisible (false); }
        bool keyPressed (const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey) { setVisible (false); return true; } return false; }
    private:
        juce::Rectangle<float> card() const;
        QualiaLookAndFeel& laf;
        juce::HyperlinkButton repoLink;
        juce::TextButton donateButton { "DONATE WITH PAYPAL" };
        juce::TextButton closeButton { "CLOSE" };
    };
}

class QualiaEQEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit QualiaEQEditor (QualiaEQProcessor&);
    ~QualiaEQEditor() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override { return filePanel != nullptr; }
    void filesDropped (const juce::StringArray& f, int x, int y) override { if (filePanel) filePanel->filesDropped (f, x, y); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (tonePanel != nullptr && tonePanel->isVisible() && tonePanel->keyPressed (k)) return true;
        return filePanel != nullptr && filePanel->keyPressed (k);
    }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void applyTheme (bool dark);
    void showAnalyserMenu();
    void saveAnalyserSettings();
    void loadAnalyserSettings();
    void swapCurves();
    void updateSummary();
    void fillCurveBox (juce::ComboBox&);
    void showTab (int t);

    QualiaEQProcessor& proc;
    ui::QualiaLookAndFeel laf;
    juce::ApplicationProperties appProps;
    bool dark = true;

    ui::ResponseDisplay display { laf };
    ui::MeterColumn meters { laf };

    std::array<juce::TextButton, 6> modeButtons;
    std::unique_ptr<juce::ParameterAttachment> modeAttachment;
    juce::TextButton analyserButton { "ANALYSER" }, themeButton;
    juce::TextButton bypassButton { "BYPASS" }, latencyButton { "LOW LATENCY" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;

    ui::Card curveCard { laf, "CURVES" }, tcCard { laf, "TIME CONSTANTS" }, outCard { laf, "OUTPUT" };
    juce::Label appliedLabel, wantedLabel, summary, infoLine;
    juce::ComboBox appliedBox, wantedBox;
    juce::TextButton swapButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> appliedAtt, wantedAtt;

    juce::TextButton tabNet { "NET RESULT" }, tabCustom { "CUSTOM CURVE" };
    ui::NetTable netTable { laf };
    ui::CustomEditor customEditor { laf, proc };

    juce::Label infraLabel, infraNote, gainLabel;
    juce::Slider infraSlider, gainSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> infraAtt, gainAtt;

    std::unique_ptr<ui::FilePanel> filePanel; // standalone only
    std::unique_ptr<ui::TonePanel> tonePanel; // standalone only
    ui::HeaderLink aboutLink;
    ui::AboutOverlay about { laf };
    juce::TooltipWindow tooltips { this, 600 };
    int lastVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QualiaEQEditor)
};
}
