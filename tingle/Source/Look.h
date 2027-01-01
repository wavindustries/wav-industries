#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

struct Look : juce::LookAndFeel_V4
{
    inline static const juce::Colour paper  { 0xffe3e0e8 }, raised { 0xfff3f1f6 }, line { 0xffbdb7c8 },
                                     ink    { 0xff2a2433 }, soft   { 0xff645c72 },
                                     mauve  { 0xffb9a3e0 }, plum   { 0xff6a4fa0 }, peach { 0xffffb38a }, record { 0xffe0483e };

    static juce::Font font (float height, bool bold = false)
    {
        static const auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansCondensed_400Regular_ttf, BinaryData::IBMPlexSansCondensed_400Regular_ttfSize);
        static const auto semi    = juce::Typeface::createSystemTypefaceFor (BinaryData::IBMPlexSansCondensed_600SemiBold_ttf, BinaryData::IBMPlexSansCondensed_600SemiBold_ttfSize);
        return juce::Font (juce::FontOptions (bold ? semi : regular).withHeight (height));
    }

    Look()
    {
        setColour (juce::Label::textColourId, ink);
        setColour (juce::TextEditor::backgroundColourId, raised);
        setColour (juce::TextEditor::textColourId, ink);
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::TextEditor::focusedOutlineColourId, plum);
        setColour (juce::TextEditor::highlightColourId, mauve);
        setColour (juce::TextEditor::highlightedTextColourId, ink);
        setColour (juce::CaretComponent::caretColourId, ink);
        setColour (juce::ComboBox::backgroundColourId, raised);
        setColour (juce::ComboBox::textColourId, ink);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::arrowColourId, soft);
        setColour (juce::PopupMenu::backgroundColourId, raised);
        setColour (juce::PopupMenu::textColourId, ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, mauve);
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::TextButton::buttonColourId, raised);
        setColour (juce::TextButton::buttonOnColourId, plum);
        setColour (juce::TextButton::textColourOffId, ink);
        setColour (juce::TextButton::textColourOnId, raised);
        setColour (juce::ToggleButton::textColourId, ink);
        setColour (juce::TooltipWindow::backgroundColourId, ink);
        setColour (juce::TooltipWindow::textColourId, raised);
        setColour (juce::TooltipWindow::outlineColourId, ink);
        setColour (juce::Slider::textBoxTextColourId, soft);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (16.0f, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override          { return font (16.0f); }
    juce::Font getPopupMenuFont() override                         { return font (16.0f); }
    juce::Font getLabelFont (juce::Label& l) override              { return l.getProperties()["own"] ? l.getFont() : font (14.0f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? c.darker (0.15f) : over ? c.brighter (0.08f) : c);
        g.fillRoundedRectangle (r, 5.0f);
        if (c == raised) { g.setColour (line); g.drawRoundedRectangle (r, 5.0f, 1.0f); }
        if (b.hasKeyboardFocus (true)) { g.setColour (plum); g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 2.0f); }
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        const float h = (float) b.getHeight();
        const juce::Rectangle<float> track (1.0f, h * 0.5f - 8.0f, 28.0f, 16.0f);
        g.setColour (b.getToggleState() ? plum : line);
        g.fillRoundedRectangle (track, 8.0f);
        g.setColour (raised);
        g.fillEllipse (b.getToggleState() ? track.getRight() - 14.0f : track.getX() + 2.0f, track.getY() + 2.0f, 12.0f, 12.0f);
        g.setColour (ink);
        g.setFont (font (15.0f));
        g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (36), juce::Justification::centredLeft);
        if (b.hasKeyboardFocus (true)) { g.setColour (plum); g.drawRoundedRectangle (track.expanded (1.0f), 9.0f, 1.0f); }
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto box = juce::Rectangle<int> (x, y, w, h).toFloat();
        const float r = juce::jmin (box.getWidth(), box.getHeight()) * 0.5f - 3.0f;
        const auto c = box.getCentre();
        const float angle = a0 + pos * (a1 - a0);
        const float from = s.getMinimum() < 0 && s.getMaximum() > 0 && s.getProperties()["bipolar"] ? a0 + (float) s.valueToProportionOfLength (0) * (a1 - a0) : a0;
        const auto stroke = juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        juce::Path track, arc;
        track.addCentredArc (c.x, c.y, r, r, 0, a0, a1, true);
        arc.addCentredArc (c.x, c.y, r, r, 0, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (line);
        g.strokePath (track, stroke);
        g.setColour (s.isEnabled() ? plum : soft.withAlpha (0.4f));
        g.strokePath (arc, stroke);

        g.setColour (raised);
        g.fillEllipse (juce::Rectangle<float> (r * 1.5f, r * 1.5f).withCentre (c));
        g.setColour (s.isEnabled() ? ink : line);
        g.drawLine ({ c.getPointOnCircumference (r * 0.3f, angle), c.getPointOnCircumference (r * 0.66f, angle) }, 2.5f);
    }
};
