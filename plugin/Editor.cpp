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
    machine.addItem("303", 1); machine.addItem("808", 2); addAndMakeVisible(machine); ma = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(s, "machine", machine);
    addChildComponent(patch); patch.setTextWhenNothingSelected("No 808 update loaded");
    pa = std::make_unique<ParameterAttachment>(*s.getParameter("patch808"), [this](float v) { patch.setSelectedId(int(v + 0.5f) + 1, dontSendNotification); }); pa->sendInitialUpdate();
    patch.onChange = [this] { if (const int id = patch.getSelectedId(); id > 0) pa->setValueAsCompleteGesture(float(id - 1)); };
    for (int i = 0; i < 26; ++i) { if (i == 0) effect.addSectionHeading("Main"); if (i == 5) effect.addSectionHeading("MFX"); effect.addItem(sp303::kEffects[i].name, i + 1); }
    addAndMakeVisible(effect); ea = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(s, "effect", effect);
    auto knob = [&](Slider& k, Label& l, const String& id, int i) { k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag); k.setTextBoxStyle(Slider::TextBoxBelow, false, 64, 18); addAndMakeVisible(k);
        l.setJustificationType(Justification::centred); addAndMakeVisible(l); sa[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(s, id, k); };
    for (int i = 0; i < 3; ++i) knob(knobs[i], labels[i], "ctrl" + String(i + 1), i);
    for (int i = 0; i < 6; ++i) { auto& k = macros[i]; k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag); k.setTextBoxStyle(Slider::TextBoxBelow, false, 74, 18); addChildComponent(k); macroL[i].setJustificationType(Justification::centred); macroL[i].setMinimumHorizontalScale(.8f);
        addChildComponent(macroL[i]); xa[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(s, "macro" + String(i + 1), k); }
    addChildComponent(chain); chain.setColour(Label::textColourId, kDim); chain.setFont(FontOptions(13.f));
    knob(in, inL, "in", 3); knob(out, outL, "out", 4); inL.setText("Input", dontSendNotification); outL.setText("Output", dontSendNotification);
    addAndMakeVisible(bypass); ba = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(s, "bypass", bypass);
    addAndMakeVisible(loadB); addAndMakeVisible(status); status.setColour(Label::textColourId, kDim); status.setFont(FontOptions(13.f));
    loadB.onClick = [this] { chooser = std::make_unique<FileChooser>("Choose an SP-303 v1.02 or SP-808 v1.050 update (.zip, or any of its .mid files)", File(), "*.zip;*.mid");
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& c) { if (c.getResult().existsAsFile()) load(c.getResult()); }); };
    setSize(780, 290); timerCallback(); startTimerHz(10);
}
void FxEditor::load(const File& f) {
    int m = 0; error = proc.loadFirmware(f, true, &m);
    if (error.isEmpty()) machine.setSelectedId(m + 1);      // show what was just loaded
    timerCallback();
}
void FxEditor::fillPatches() {
    static const std::pair<const char*, const char*> groups[] = {{"DL:", "Delay"}, {"IS:", "Isolator"}, {"CC:", "Center cancel"}, {"CH:", "Chorus"}, {"PT:", "Pitch"}, {"FL:", "Flanger"}, {"WA:", "Wah"}, {"PH:", "Phaser"},
        {"LF:", "Lo-fi and distortion"}, {"RV:", "Reverb"}, {"DN:", "Dynamics and EQ"}, {"SL:", "Slicer"}};
    patch.clear(dontSendNotification); String last;
    for (size_t i = 0; i < list->size(); ++i) { const String n((*list)[i].name), key = n.substring(0, 3); String h = "Basic algorithms"; for (auto& g : groups) if (key == g.first) h = g.second;
        if (h != last) { patch.addSectionHeading(h); last = h; } patch.addItem(h == "Basic algorithms" ? n : n.substring(3), int(i) + 1); }
    patch.setSelectedId(proc.currentPatch() + 1, dontSendNotification);
}
void FxEditor::setMachine(int m) {
    shownMachine = m; const bool b = m == FxProcessor::m808; effect.setVisible(!b); patch.setVisible(b); chain.setVisible(b);
    for (int i = 0; i < 3; ++i) { knobs[i].setVisible(!b); labels[i].setVisible(!b); } shownPatch = -1;
    if (!b) for (int i = 0; i < 6; ++i) { macros[i].setVisible(false); macroL[i].setVisible(false); }
}
void FxEditor::timerCallback() {
    if (const auto l = proc.patches(); l != list) { list = l; if (list) fillPatches(); shownPatch = -1; }
    const int m = proc.currentMachine(); if (m != shownMachine) setMachine(m);
    if (const int e = effect.getSelectedItemIndex(); e != shown && e >= 0) { shown = e; for (int i = 0; i < 3; ++i) labels[i].setText(sp303::kEffects[e].knob[i], dontSendNotification); }
    if (const int p = proc.currentPatch(); m == FxProcessor::m808 && p != shownPatch) { shownPatch = p; const bool ok = list && p < int(list->size());
        chain.setText(ok ? String((*list)[size_t(p)].blocks) : String(), dontSendNotification);
        for (int i = 0; i < 6; ++i) { const auto* x = ok ? &(*list)[size_t(p)].macros[size_t(i)] : nullptr; const bool on = x && x->param >= 0 && x->min != x->max;
            macros[i].setVisible(on); macroL[i].setVisible(on); if (on) { macroL[i].setText(x->name, dontSendNotification); macros[i].updateText(); macros[i].setDoubleClickReturnValue(true, x->position()); } } }
    status.setText(error.isNotEmpty() ? "Could not load: " + error : proc.hasFirmware(m) ? (m == FxProcessor::m808 ? "SP-808 v1.050 update loaded" : "SP-303 v1.02 update loaded")
        : String("Passing audio through. Load or drop your ") + (m == FxProcessor::m808 ? "SP-808 v1.050" : "SP-303 v1.02") + " update to start.", dontSendNotification);
}
void FxEditor::paint(Graphics& g) { g.fillAll(kBg); g.setColour(kInk); g.setFont(FontOptions(19.f, Font::bold)); g.drawText("MR2 FX", 20, 14, 120, 28, Justification::centredLeft); g.setColour(Colour(0xff454a52)); g.fillRect(612, 62, 1, 172); }
void FxEditor::resized() {
    machine.setBounds(110, 14, 70, 28); effect.setBounds(190, 14, 250, 28); patch.setBounds(190, 14, 250, 28); bypass.setBounds(660, 14, 100, 28);
    for (int i = 0; i < 3; ++i) { labels[i].setBounds(70 + i * 160, 62, 160, 20); knobs[i].setBounds(97 + i * 160, 84, 105, 130); }
    for (int i = 0; i < 6; ++i) { macroL[i].setBounds(10 + i * 99, 74, 99, 20); macros[i].setBounds(17 + i * 99, 96, 85, 110); } chain.setBounds(16, 216, 590, 20);
    inL.setBounds(620, 62, 72, 20); in.setBounds(624, 92, 66, 92); outL.setBounds(696, 62, 72, 20); out.setBounds(700, 92, 66, 92);
    loadB.setBounds(20, 246, 130, 28); status.setBounds(158, 246, 600, 28);
}
