#pragma once
#include "Plugin.h"
class FxEditor final : public juce::AudioProcessorEditor, private juce::Timer, public juce::FileDragAndDropTarget {
public:
    explicit FxEditor(FxProcessor&);
    ~FxEditor() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics&) override; void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& f, int, int) override { load(juce::File(f[0])); }
private:
    struct Look : juce::LookAndFeel_V4 { Look(); void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override; } look;
    FxProcessor& proc; juce::ComboBox effect, effect404, effect606, patch, machine; juce::Slider dials[sp606::kMaxParams]; juce::Label dialL[sp606::kMaxParams], note; juce::TextButton pageB; int page = 0, pages = 1, shown606 = -1; juce::Slider macros[6]; juce::Label macroL[6], chain; juce::Slider knobs[3], in, out; juce::Label labels[3], inL, outL, status; juce::TextButton loadB{"Load firmware..."}; juce::ToggleButton bypass{"Bypass"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> ea, ea4;  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> ea6; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> da[sp606::kMaxParams]; FxProcessor::Names606 names; void showPage();
    std::unique_ptr<juce::ParameterAttachment> pa; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xa[6]; FxProcessor::Patches list; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sa[5]; std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> ba;
    std::unique_ptr<juce::FileChooser> chooser; juce::String error; int shown = -1, shownMachine = -1, shownPatch = -1; void chooseMachine(int); void set(const juce::String& id, float value); void fillPatches(); void setMachine(int);
    void load(const juce::File&); void timerCallback() override;
};
