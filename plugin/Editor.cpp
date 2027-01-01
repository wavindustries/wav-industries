#include "Editor.h"
using namespace juce;
static const Colour kBg(0xff23262b), kPanel(0xff2e3238), kInk(0xffece7dc), kDim(0xff9b9a93), kHot(0xfff2a33a);
FxEditor::Look::Look() {
    setColour(ComboBox::backgroundColourId, kPanel); setColour(ComboBox::textColourId, kInk); setColour(ComboBox::outlineColourId, Colour(0xff454a52)); setColour(ComboBox::arrowColourId, kHot);
    setColour(PopupMenu::backgroundColourId, kPanel); setColour(PopupMenu::textColourId, kInk); setColour(PopupMenu::highlightedBackgroundColourId, kHot); setColour(PopupMenu::highlightedTextColourId, kBg);
    setColour(TextButton::buttonColourId, kPanel); setColour(TextButton::textColourOffId, kInk); setColour(Slider::textBoxTextColourId, kInk); setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour(Label::textColourId, kInk); setColour(ToggleButton::textColourId, kInk); setColour(ToggleButton::tickColourId, kHot); setColour(ToggleButton::tickDisabledColourId, kDim);
}
void FxEditor::Look::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider&) {
    const auto b = Rectangle<int>(x, y, w, h).toFloat().reduced(6); const float r = jmin(b.getWidth(), b.getHeight()) / 2, a = a0 + pos * (a1 - a0); const auto c = b.getCentre();
    Path t; t.addCentredArc(c.x, c.y, r, r, 0, a0, a1, true); g.setColour(Colour(0xff454a52)); g.strokePath(t, PathStrokeType(4, PathStrokeType::curved, PathStrokeType::rounded));
    Path v; v.addCentredArc(c.x, c.y, r, r, 0, a0, a, true); g.setColour(kHot); g.strokePath(v, PathStrokeType(4, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(kPanel); g.fillEllipse(c.x - r + 9, c.y - r + 9, 2 * r - 18, 2 * r - 18); g.setColour(kInk); g.drawLine(Line<float>(c.getPointOnCircumference(r * .35f, a), c.getPointOnCircumference(r - 13, a)), 3);
}
FxEditor::FxEditor(FxProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setLookAndFeel(&look); auto& s = p.state;
    for (int i = 0; i < 26; ++i) { if (i == 0) effect.addSectionHeading("Main"); if (i == 5) effect.addSectionHeading("MFX"); effect.addItem(sp303::kEffects[i].name, i + 1); }
    addAndMakeVisible(effect); ea = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(s, "effect", effect);
    auto knob = [&](Slider& k, Label& l, const String& id, int i) { k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag); k.setTextBoxStyle(Slider::TextBoxBelow, false, 64, 18); addAndMakeVisible(k);
        l.setJustificationType(Justification::centred); addAndMakeVisible(l); sa[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(s, id, k); };
    for (int i = 0; i < 3; ++i) knob(knobs[i], labels[i], "ctrl" + String(i + 1), i);
    knob(in, inL, "in", 3); knob(out, outL, "out", 4); inL.setText("Input", dontSendNotification); outL.setText("Output", dontSendNotification);
    addAndMakeVisible(bypass); ba = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(s, "bypass", bypass);
    addAndMakeVisible(loadB); addAndMakeVisible(status); status.setColour(Label::textColourId, kDim); status.setFont(FontOptions(13.f));
    loadB.onClick = [this] { chooser = std::make_unique<FileChooser>("Choose the SP-303 v1.02 update (.zip, or any of its .mid files)", File(), "*.zip;*.mid");
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& c) { if (c.getResult().existsAsFile()) load(c.getResult()); }); };
    setSize(560, 290); timerCallback(); startTimerHz(10);
}
void FxEditor::load(const File& f) { error = proc.loadFirmware(f); timerCallback(); }
void FxEditor::timerCallback() {
    if (const int e = effect.getSelectedItemIndex(); e != shown && e >= 0) { shown = e; for (int i = 0; i < 3; ++i) labels[i].setText(sp303::kEffects[e].knob[i], dontSendNotification); }
    status.setText(error.isNotEmpty() ? "Could not load: " + error : proc.hasFirmware() ? "Firmware v1.02 loaded" : "Passing audio through. Load or drop your SP-303 v1.02 update to start.", dontSendNotification);
}
void FxEditor::paint(Graphics& g) { g.fillAll(kBg); g.setColour(kInk); g.setFont(FontOptions(19.f, Font::bold)); g.drawText("MR2 FX", 20, 14, 120, 28, Justification::centredLeft); g.setColour(Colour(0xff454a52)); g.fillRect(396, 62, 1, 172); }
void FxEditor::resized() {
    effect.setBounds(130, 14, 250, 28); bypass.setBounds(440, 14, 100, 28);
    for (int i = 0; i < 3; ++i) { labels[i].setBounds(14 + i * 125, 62, 125, 20); knobs[i].setBounds(24 + i * 125, 84, 105, 130); }
    inL.setBounds(402, 62, 72, 20); in.setBounds(406, 92, 66, 92); outL.setBounds(476, 62, 72, 20); out.setBounds(480, 92, 66, 92);
    loadB.setBounds(20, 246, 130, 28); status.setBounds(158, 246, 390, 28);
}
