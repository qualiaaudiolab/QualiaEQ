// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - colour themes and LookAndFeel
#pragma once
#include <JuceHeader.h>

namespace qeq::ui
{
struct Palette
{
    juce::Colour bg, panel, panelEdge, graphBg, grid, gridStrong, text, textDim, accent, accentText,
                 accentSoft, curveIdeal, analyserIn, analyserOut, error, warn, meterBg;
};

inline Palette darkPalette()
{
    Palette p;
    p.bg          = juce::Colour (0xff15181c);
    p.panel       = juce::Colour (0xff1e2227);
    p.panelEdge   = juce::Colour (0xff2b3036);
    p.graphBg     = juce::Colour (0xff111316);
    p.grid        = juce::Colour (0xff23282e);
    p.gridStrong  = juce::Colour (0xff343a42);
    p.text        = juce::Colour (0xffd5dbe1);
    p.textDim     = juce::Colour (0xff7f8892);
    p.accent      = juce::Colour (0xff36b374); // Qualia logo green
    p.accentText  = juce::Colour (0xff4fcb8b);
    p.accentSoft  = juce::Colour (0x3336b374);
    p.curveIdeal  = juce::Colour (0xfff2f4f6);
    p.analyserIn  = juce::Colour (0xff5b6672);
    p.analyserOut = juce::Colour (0xff3d7f62);
    p.error       = juce::Colour (0xffe0a84f);
    p.warn        = juce::Colour (0xfff0523d);
    p.meterBg     = juce::Colour (0xff0c0e10);
    return p;
}

inline Palette lightPalette()
{
    Palette p;
    p.bg          = juce::Colour (0xffe9e7e4);
    p.panel       = juce::Colour (0xfff7f6f4);
    p.panelEdge   = juce::Colour (0xffd6d3cf);
    p.graphBg     = juce::Colour (0xffffffff);
    p.grid        = juce::Colour (0xffeceae7);
    p.gridStrong  = juce::Colour (0xffd3d0cc);
    p.text        = juce::Colour (0xff231f20); // Qualia ink
    p.textDim     = juce::Colour (0xff6e6a6b);
    p.accent      = juce::Colour (0xff36b374);
    p.accentText  = juce::Colour (0xff1d7a4b); // Qualia accessible green
    p.accentSoft  = juce::Colour (0x2636b374);
    p.curveIdeal  = juce::Colour (0xff231f20);
    p.analyserIn  = juce::Colour (0xffb9b5b1);
    p.analyserOut = juce::Colour (0xff9fd8bb);
    p.error       = juce::Colour (0xffb7741c);
    p.warn        = juce::Colour (0xffb3261e);
    p.meterBg     = juce::Colour (0xffdedbd7);
    return p;
}

class Fonts
{
public:
    static Fonts& get()
    {
        static Fonts f;
        return f;
    }
    juce::Font regular (float h) const { return juce::Font (juce::FontOptions (reg).withHeight (h)); }
    juce::Font semibold (float h) const { return juce::Font (juce::FontOptions (semi).withHeight (h)); }
    juce::Typeface::Ptr reg, semi;

private:
    Fonts();
};

class QualiaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    QualiaLookAndFeel();
    void setPalette (const Palette& p);
    const Palette& pal() const { return palette; }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return Fonts::get().regular (13.5f); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return Fonts::get().regular (14.0f); }
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return Fonts::get().semibold (12.5f); }

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override; // never squeezes text: cuts with an ellipsis instead

private:
    Palette palette;
};
}
