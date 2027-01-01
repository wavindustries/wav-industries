#pragma once
#include "Look.h"
#include "PluginProcessor.h"
#include "WaveformView.h"

class TingleEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit TingleEditor (TingleProcessor&);
    ~TingleEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    class Browser;
    struct Knob : juce::Component
    {
        Knob (TingleProcessor&, const char* id, const char* name, const char* tip, bool bipolar = false);
        void resized() override;
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label name;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };
    struct Meter : juce::Component { void paint (juce::Graphics&) override; float level = 0; };

    void timerCallback() override;
    void findVideo();
    void open (const juce::String& url, bool embedded);
    void toggleRecord();
    void showKeyEntry (bool);
    void saveKey();
    void refreshMode();
    juce::String apiKey() const { return proc.settings.getValue ("youtubeApiKey"); }

    TingleProcessor& proc;
    Look look;
    std::unique_ptr<Browser> browser;

    juce::TextButton find { "Random ASMR" }, keyButton, record { "Record" }, load { "Load" }, normalise { "Normalise" }, exportWav { "Export WAV" },
                     sampler { "Sampler" }, grains { "Grains" }, keySave { "Save" }, keyCancel { "Cancel" }, keyGet { "Get a free key" };
    juce::ToggleButton creativeCommons { "Creative Commons only" }, loop { "Loop" };
    juce::TextEditor keyEntry;
    juce::ComboBox source;
    juce::Label videoTitle, timeLabel, statusLabel;
    Meter meter;
    WaveformView waveform;
    std::vector<std::unique_ptr<Knob>> grainKnobs, voiceKnobs;
    juce::MidiKeyboardComponent keys;
    juce::AudioProcessorValueTreeState::ButtonAttachment loopAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String finderMessage;
    juce::TooltipWindow tooltips { this, 600 };
    juce::Rectangle<int> videoArea;
};
