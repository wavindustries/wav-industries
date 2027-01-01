#pragma once
#include "../core/Engine.h"
#include "../core/Resampler.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>
class FxProcessor final : public juce::AudioProcessor {
public:
    FxProcessor();
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && (l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainInputChannelSet() == juce::AudioChannelSet::mono()); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }
    // Accepts a zip of the update, a folder, or any one of the eight .mid files. Returns an error or an empty string.
    juce::String loadFirmware(const juce::File&, bool remember = true);
    bool hasFirmware() const { return ready.load(); }
    juce::AudioProcessorValueTreeState state;
private:
    struct Rig { sp303::Firmware fw; std::unique_ptr<sp303::Engine> engine; };
    std::unique_ptr<Rig> rig; juce::SpinLock lock; std::atomic<bool> ready{false};
    std::atomic<float>*effect, *knob[3], *inGain, *outGain; juce::RangedAudioParameter* bypass;
    int activeEffect = -1; double rate = 44100; sp303::Resampler down, up; bool resample = false;
    std::vector<float> fifoL, fifoR, dryL, dryR; size_t rd = 0, wr = 0, dryPos = 0; int latency = 0;
    float gIn = 1, gOut = 1, mix = 1;
    void resetStreams(); void runEngine(float& l, float& r);
    static juce::PropertiesFile::Options options();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxProcessor)
};
