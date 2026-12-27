// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "Theme.h"
#include <BinaryData.h>

namespace qeq::ui
{
Fonts::Fonts()
{
    reg  = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_otf, (size_t) BinaryData::InterRegular_otfSize);
    semi = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_otf, (size_t) BinaryData::InterSemiBold_otfSize);
}

QualiaLookAndFeel::QualiaLookAndFeel()
{
    setPalette (darkPalette());
}

juce::Typeface::Ptr QualiaLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.isBold()) return Fonts::get().semi;
    return Fonts::get().reg;
}

void QualiaLookAndFeel::setPalette (const Palette& p)
{
    palette = p;
    auto scheme = getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, p.bg);
    scheme.setUIColour (ColourScheme::widgetBackground, p.panel);
    scheme.setUIColour (ColourScheme::menuBackground, p.panel);
    scheme.setUIColour (ColourScheme::outline, p.panelEdge);
    scheme.setUIColour (ColourScheme::defaultText, p.text);
    scheme.setUIColour (ColourScheme::defaultFill, p.accent);
    scheme.setUIColour (ColourScheme::highlightedText, p.text);
    scheme.setUIColour (ColourScheme::highlightedFill, p.accentSoft);
    scheme.setUIColour (ColourScheme::menuText, p.text);
    setColourScheme (scheme);

    setColour (juce::ComboBox::backgroundColourId, p.graphBg);
    setColour (juce::ComboBox::textColourId, p.text);
    setColour (juce::ComboBox::outlineColourId, p.panelEdge);
    setColour (juce::ComboBox::arrowColourId, p.accent);
    setColour (juce::PopupMenu::backgroundColourId, p.panel);
    setColour (juce::PopupMenu::textColourId, p.text);
    setColour (juce::PopupMenu::headerTextColourId, p.accentText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, p.accentSoft);
    setColour (juce::PopupMenu::highlightedTextColourId, p.text);
    setColour (juce::Label::textColourId, p.text);
    setColour (juce::TextEditor::backgroundColourId, p.graphBg);
    setColour (juce::TextEditor::textColourId, p.text);
    setColour (juce::TextEditor::outlineColourId, p.panelEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour (juce::TextEditor::highlightColourId, p.accentSoft);
    setColour (juce::CaretComponent::caretColourId, p.accent);
    setColour (juce::Slider::textBoxTextColourId, p.text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, p.panel);
    setColour (juce::TooltipWindow::textColourId, p.text);
    setColour (juce::TooltipWindow::outlineColourId, p.panelEdge);
    setColour (juce::ScrollBar::thumbColourId, p.gridStrong);
    setColour (juce::ResizableWindow::backgroundColourId, p.bg);
}

void QualiaLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (palette.graphBg);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.hasKeyboardFocus (true) || box.isMouseOver (true) ? palette.accent.withAlpha (0.7f) : palette.panelEdge);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);

    juce::Path arrow;
    const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (palette.accent);
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void QualiaLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void QualiaLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (palette.panel);
    g.setColour (palette.panelEdge);
    g.drawRect (0, 0, w, h);
}

void QualiaLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setFont (Fonts::get().semibold (11.5f));
    g.setColour (palette.accentText);
    g.drawFittedText (name.toUpperCase(), area.reduced (12, 0).withTrimmedTop (4), juce::Justification::bottomLeft, 1, 1.0f);
}

void QualiaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState() || (bool) b.getProperties().getWithDefault ("accentFill", false);
    const bool warn = (bool) b.getProperties().getWithDefault ("warn", false);
    const auto onColour = warn ? palette.warn : palette.accent;
    const float rad = 4.0f;
    auto fill = on ? onColour : palette.graphBg;
    if (! on && (over || down)) fill = palette.accentSoft;
    g.setColour (fill);

    const bool L = ! b.isConnectedOnLeft(), R = ! b.isConnectedOnRight();
    juce::Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), rad, rad, L, R, L, R);
    g.fillPath (p);
    g.setColour (on ? onColour : palette.panelEdge);
    g.strokePath (p, juce::PathStrokeType (1.0f));
}

void QualiaLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    const bool on = b.getToggleState() || (bool) b.getProperties().getWithDefault ("accentFill", false);
    const bool warn = (bool) b.getProperties().getWithDefault ("warn", false);
    g.setColour (on ? (warn ? juce::Colours::white : juce::Colour (0xff0f1a14)) : palette.text.withAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, 1, 1.0f);
}

void QualiaLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const float s = 14.0f;
    auto box = juce::Rectangle<float> (2.0f, ((float) b.getHeight() - s) * 0.5f, s, s);
    g.setColour (b.getToggleState() ? palette.accent : palette.graphBg);
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (b.getToggleState() ? palette.accent : (over ? palette.accent.withAlpha (0.6f) : palette.panelEdge));
    g.drawRoundedRectangle (box, 3.0f, 1.0f);
    if (b.getToggleState())
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + 3.5f, box.getCentreY());
        tick.lineTo (box.getX() + 6.0f, box.getBottom() - 4.0f);
        tick.lineTo (box.getRight() - 3.0f, box.getY() + 4.0f);
        g.setColour (juce::Colour (0xff0f1a14));
        g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (b.getButtonText().isNotEmpty())
    {
        g.setColour (palette.text);
        g.setFont (Fonts::get().regular (13.0f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) s + 8), juce::Justification::centredLeft, 1, 1.0f);
    }
}

void QualiaLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                          juce::Slider::SliderStyle, juce::Slider& s)
{
    auto track = juce::Rectangle<float> ((float) x, (float) y + (float) h * 0.5f - 3.0f, (float) w, 6.0f);
    g.setColour (palette.graphBg);
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (palette.panelEdge);
    g.drawRoundedRectangle (track, 3.0f, 1.0f);

    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float zeroX = bipolar ? (float) s.getPositionOfValue (0.0) : (float) x;
    auto fill = juce::Rectangle<float>::leftTopRightBottom (std::min (zeroX, pos), track.getY(), std::max (zeroX, pos), track.getBottom());
    g.setColour (s.isEnabled() ? palette.accent : palette.textDim.withAlpha (0.4f));
    g.fillRoundedRectangle (fill, 3.0f);

    const float tr = 7.0f;
    g.setColour (s.isEnabled() ? palette.curveIdeal : palette.textDim);
    g.fillEllipse (pos - tr, track.getCentreY() - tr, tr * 2, tr * 2);
    g.setColour (s.isEnabled() ? palette.accent : palette.panelEdge);
    g.drawEllipse (pos - tr, track.getCentreY() - tr, tr * 2, tr * 2, 1.5f);
}

juce::Label* QualiaLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (Fonts::get().semibold (13.0f));
    l->setJustificationType (juce::Justification::centredRight);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::textColourId, palette.text);
    return l;
}

void QualiaLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor&)
{
    g.setColour (palette.graphBg);
    g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, (float) w, (float) h), 3.0f);
}

void QualiaLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& t)
{
    g.setColour (t.hasKeyboardFocus (true) ? palette.accent : palette.panelEdge);
    g.drawRoundedRectangle (juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1, (float) h - 1), 3.0f, 1.0f);
}

void QualiaLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    g.fillAll (label.findColour (juce::Label::backgroundColourId));
    const float alpha = label.isEnabled() ? 1.0f : 0.5f;
    if (! label.isBeingEdited())
    {
        const juce::Font font (getLabelFont (label));
        g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (alpha));
        g.setFont (font);
        auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());
        g.drawFittedText (label.getText(), area, label.getJustificationType(),
                          juce::jmax (1, (int) ((float) area.getHeight() / font.getHeight())), 1.0f);
        g.setColour (label.findColour (juce::Label::outlineColourId).withMultipliedAlpha (alpha));
    }
    else if (label.isEnabled())
        g.setColour (label.findColour (juce::Label::outlineColourId));
    g.drawRect (label.getLocalBounds());
}
}
