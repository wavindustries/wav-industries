// NOSUM panel: the walker strides over the sequencer in front of the whale.
#pragma once
#include <BinaryData.h>

namespace ui {
const juce::Colour ink(0xff10131f), navy(0xff1d2746), sea(0xff3f5fae), cream(0xfff4eedd), orange(0xffd9822b);
inline juce::Colour noteColour(int n) {
    static const juce::uint32 c[] = { 0xffb23a55, 0xffd5505a, 0xffea7a55, 0xffef9d52, 0xfff2c46d,
                                      0xffc9cf62, 0xff35b56a, 0xff4fb7b0, 0xff74a9d8, 0xffa9c4e6 };
    return juce::Colour(c[n]);
}
constexpr int W = 960, H = 947, sceneH = 645;
constexpr float gridLeft = 28.f, colW = (W - 28.f - 56.f) / 10.f;
inline float columnCentre(int s) { return gridLeft + (s + 0.5f) * colW; }

class Look : public juce::LookAndFeel_V4 {
public:
    Look() {
        setColour(juce::ComboBox::backgroundColourId, cream); setColour(juce::ComboBox::textColourId, ink);
        setColour(juce::ComboBox::outlineColourId, ink); setColour(juce::ComboBox::arrowColourId, ink);
        setColour(juce::PopupMenu::backgroundColourId, cream); setColour(juce::PopupMenu::textColourId, ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, sea); setColour(juce::PopupMenu::highlightedTextColourId, cream);
        setColour(juce::Label::textColourId, cream); setColour(juce::ToggleButton::textColourId, cream);
        setColour(juce::ToggleButton::tickColourId, orange); setColour(juce::ToggleButton::tickDisabledColourId, cream);
        setColour(juce::Slider::textBoxTextColourId, cream); setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::rotarySliderFillColourId, orange); setColour(juce::Slider::rotarySliderOutlineColourId, sea);
        setColour(juce::Slider::thumbColourId, cream);
    }
};

class Scene : public juce::Component, private juce::Timer {
public:
    explicit Scene(NosumProcessor& pr) : proc(pr),
        photo(juce::ImageCache::getFromMemory(BinaryData::whale_jpg, BinaryData::whale_jpgSize)),
        sheet(juce::ImageCache::getFromMemory(BinaryData::walker_png, BinaryData::walker_pngSize)) { startTimerHz(60); }
    void paint(juce::Graphics& g) override {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(photo, getLocalBounds().toFloat());
        g.setColour(cream.withAlpha(0.95f));
        for (auto& d : drops) g.fillEllipse(d.x - d.r, d.y - d.r, d.r * 2, d.r * 2);
        // walker: feet on the pavement
        constexpr float k = 0.88f, footX = 136.f, footY = 384.f, ground = 628.f;
        g.setColour(ink.withAlpha(0.25f)); g.fillEllipse(x - 60.f, ground - 10.f, 120.f, 20.f);
        g.setOpacity(1.0f);
        const int f = ((int) frame) % 24, row = walkingSteps ? 0 : 1;
        g.drawImage(sheet.getClippedImage({ f * 300, row * 440, 300, 440 }),
                    juce::Rectangle<float>(x - footX * k, ground - footY * k, 300 * k, 440 * k));
        auto text = [&](const juce::String& t, juce::Rectangle<int> r, float size) {
            g.setFont(juce::FontOptions(size, juce::Font::bold));
            g.setColour(ink);
            for (int dx = -2; dx <= 2; ++dx) for (int dy = -2; dy <= 2; ++dy) g.drawText(t, r.translated(dx, dy), juce::Justification::centredLeft);
            g.setColour(cream); g.drawText(t, r, juce::Justification::centredLeft);
        };
        text("NOSUM", { 28, 18, 360, 70 }, 68.f);
        text(".wav industries", { 32, 86, 300, 26 }, 21.f);
        g.setColour(cream.withAlpha(0.8f)); g.setFont(juce::FontOptions(11.f));
        g.drawText("Photo: John Margolies / Library of Congress", getLocalBounds().reduced(8, 3), juce::Justification::bottomRight);
    }
private:
    struct Drop { float x, y, vx, vy, r; };
    void spout() {
        for (int i = 0; i < 9 && drops.size() < 120; ++i) {
            const float side = rng.nextBool() ? 1.f : -1.f;
            drops.push_back({ 610.f + side * 24.f, 70.f, side * (0.3f + rng.nextFloat() * 1.6f), -1.2f - rng.nextFloat() * 2.2f, 1.5f + rng.nextFloat() * 3.f });
        }
    }
    void timerCallback() override {
        const int step = proc.playing.load();
        int keys = 0;
        for (int n = 60; n <= 76; ++n) keys += proc.keyboard.isNoteOn(1, n) ? 1 : 0;
        walkingSteps = step >= 0;
        if (walkingSteps) {
            const float target = juce::jmin(columnCentre(step), 842.f);
            if (target < x - 200.f) x = target;                   // wrapped back to step 1
            else x += (target - x) * 0.2f;
            // one footfall per sequencer step, capped so fast patterns stay readable
            frame += juce::jmin(0.9f, 12.f / (juce::jmax(0.03f, proc.stepTime.load()) * 60.f));
            if (step != lastStep && (int) proc.state.getRawParameterValue("step" + juce::String(step + 1))->load() > 0) spout();
        } else if (keys > 0) frame += 0.4f;
        else frame = 0;
        if (keys > lastKeys) spout();
        if (frame >= 24.f) frame -= 24.f;
        lastStep = step; lastKeys = keys;
        for (auto& d : drops) { d.x += d.vx; d.y += d.vy; d.vy += 0.14f; }
        drops.erase(std::remove_if(drops.begin(), drops.end(), [](const Drop& d) { return d.y > 125.f; }), drops.end());
        repaint();
    }
    NosumProcessor& proc;
    juce::Image photo, sheet;
    std::vector<Drop> drops;
    juce::Random rng;
    float x = columnCentre(2), frame = 0;
    int lastStep = -1, lastKeys = 0;
    bool walkingSteps = false;
};

class Grid : public juce::Component, private juce::Timer {
public:
    explicit Grid(NosumProcessor& pr) : proc(pr) { startTimerHz(30); }
    void paint(juce::Graphics& g) override {
        const int lit = proc.playing.load(), range = 4 + 2 * (int) proc.state.getRawParameterValue("range")->load();
        for (int s = 0; s < 10; ++s) {
            const int note = value(s);
            for (int n = 0; n < 10; ++n) {
                auto r = cell(s, n).reduced(2.f, 1.f);
                auto c = note == n ? noteColour(n) : (s == lit ? sea : navy);
                g.setColour(s >= range ? c.withMultipliedAlpha(0.3f) : c);
                g.fillRoundedRectangle(r, 4.f);
            }
        }
        g.setColour(cream); g.setFont(juce::FontOptions(11.f));
        for (int n = 0; n < 10; ++n) g.drawText(kNoteNames[n], cell(0, n).withX(0).withWidth(gridLeft - 4), juce::Justification::centredRight);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        const int s = (int) std::floor((e.position.x - gridLeft) / colW), n = 9 - (int) (e.position.y / ch());
        if (s < 0 || s > 9 || n < 0 || n > 9) return;
        auto* param = proc.state.getParameter(stepId(s));
        const int next = value(s) == n ? 0 : n + 1;
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->convertTo0to1((float) next));
        param->endChangeGesture();
    }
private:
    int value(int s) const { return (int) proc.state.getRawParameterValue(stepId(s))->load() - 1; }
    void timerCallback() override { repaint(); }
    float ch() const { return getHeight() / 10.f; }
    juce::Rectangle<float> cell(int s, int n) const { return { gridLeft + s * colW, (9 - n) * ch(), colW, ch() }; }
    NosumProcessor& proc;
};

// The toy's ten white keys.
class Keys : public juce::Component, private juce::Timer {
public:
    explicit Keys(NosumProcessor& pr) : proc(pr) { startTimerHz(30); }
    ~Keys() override { release(); }
    void paint(juce::Graphics& g) override {
        for (int i = 0; i < 10; ++i) {
            auto r = juce::Rectangle<float>(gridLeft + i * colW, 0.f, colW, (float) getHeight()).reduced(2.f, 1.f);
            g.setColour(proc.keyboard.isNoteOn(1, 60 + nosum::kKeySemis[i]) ? orange : cream); g.fillRoundedRectangle(r, 5.f);
            g.setColour(noteColour(i)); g.fillRect(r.removeFromTop(8.f).reduced(3.f, 2.f));
            g.setColour(ink); g.setFont(juce::FontOptions(14.f, juce::Font::bold)); g.drawText(kNoteNames[i], r, juce::Justification::centred);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override { press(e); }
    void mouseDrag(const juce::MouseEvent& e) override { press(e); }
    void mouseUp(const juce::MouseEvent&) override { release(); }
private:
    void press(const juce::MouseEvent& e) {
        const int i = (int) std::floor((e.position.x - gridLeft) / colW);
        const int note = i >= 0 && i < 10 ? 60 + nosum::kKeySemis[i] : -1;
        if (note == down) return;
        release(); down = note;
        if (down >= 0) proc.keyboard.noteOn(1, down, 0.8f);
    }
    void release() { if (down >= 0) proc.keyboard.noteOff(1, down, 0.f); down = -1; }
    void timerCallback() override { repaint(); }
    NosumProcessor& proc;
    int down = -1;
};

class Panel : public juce::Component {
public:
    explicit Panel(NosumProcessor& p) : proc(p), scene(p), grid(p), keys(p) {
        setLookAndFeel(&lf);
        addAndMakeVisible(scene); addAndMakeVisible(grid); addAndMakeVisible(keys);
        scene.setBounds(0, 0, W, sceneH); grid.setBounds(0, sceneH + 4, W, 146); keys.setBounds(0, sceneH + 154, W, 44);
        const int y = sceneH + 202;
        int i = 0;
        for (auto* id : { "speed", "pitch", "width", "speaker" })
            addSlider(id, juce::StringArray{ "Speed", "Pitch", "Pulse width", "Speaker" }[i], { 12 + i * 106, y, 106, 98 }), ++i;
        addChoice("mode", "Mode", { 450, y + 2, 168, 46 });      addChoice("range", "Range", { 624, y + 2, 168, 46 });
        addChoice("volume", "Volume", { 450, y + 50, 168, 46 }); addChoice("division", "Sync step", { 624, y + 50, 168, 46 });
        addToggle("sync", "Sync to DAW", { 800, y + 20, 156, 26 }); addToggle("chromatic", "Chromatic MIDI", { 800, y + 68, 156, 26 });
        setSize(W, H);
    }
    ~Panel() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics& g) override { g.fillAll(ink); }
private:
    void addLabel(const juce::String& t, juce::Rectangle<int> r) {
        auto* l = labels.add(new juce::Label({}, t)); l->setJustificationType(juce::Justification::centred); l->setBounds(r); addAndMakeVisible(l); }
    void addChoice(const juce::String& id, const juce::String& name, juce::Rectangle<int> r) {
        addLabel(name, r.removeFromTop(18)); auto* b = boxes.add(new juce::ComboBox());
        b->addItemList(static_cast<juce::AudioParameterChoice*>(proc.state.getParameter(id))->choices, 1);
        b->setBounds(r.reduced(2, 1)); addAndMakeVisible(b);
        ba.add(new juce::AudioProcessorValueTreeState::ComboBoxAttachment(proc.state, id, *b)); }
    void addSlider(const juce::String& id, const juce::String& name, juce::Rectangle<int> r) {
        addLabel(name, r.removeFromTop(18));
        auto* s = sliders.add(new juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
        s->setBounds(r); addAndMakeVisible(s);
        sa.add(new juce::AudioProcessorValueTreeState::SliderAttachment(proc.state, id, *s));
        if (id == "speed") s->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(stepSeconds((float) v) * 1000.0)) + " ms"; };
        else s->textFromValueFunction = [](double v) { return juce::String(v, 2); };
        s->updateText(); }
    void addToggle(const juce::String& id, const juce::String& name, juce::Rectangle<int> r) {
        auto* t = toggles.add(new juce::ToggleButton(name)); t->setBounds(r); addAndMakeVisible(t);
        ta.add(new juce::AudioProcessorValueTreeState::ButtonAttachment(proc.state, id, *t)); }
    NosumProcessor& proc;
    Look lf;
    Scene scene; Grid grid; Keys keys;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::ComboBox> boxes;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::ToggleButton> toggles;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> ba;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> sa;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> ta;
};
}

// Resizable with a fixed shape; everything scales together.
class NosumEditor : public juce::AudioProcessorEditor {
public:
    explicit NosumEditor(NosumProcessor& p) : AudioProcessorEditor(p), panel(p) {
        addAndMakeVisible(panel);
        setResizable(true, true);
        setResizeLimits(576, 568, 1440, 1421);
        getConstrainer()->setFixedAspectRatio((double) ui::W / ui::H);
        setSize(768, 758);
    }
    void resized() override { panel.setTransform(juce::AffineTransform::scale(getWidth() / (float) ui::W)); }
private:
    ui::Panel panel;
};
