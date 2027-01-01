#pragma once
#include "../core/Engine.h"
#include "../core/Resampler.h"
#include "../core/Sp404.h"
#include "../core/Sp606.h"
#include "../core/Sp808.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>
class FxProcessor final : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater {
public:
    FxProcessor(); ~FxProcessor() override;
    enum Machine { m303, m808, m404, m606, kMachines };
    static constexpr int kPatches = 83;
    using Patches = std::shared_ptr<const std::vector<sp808::Preset>>;
    struct Info606 { sp606::Firmware fw; std::vector<std::vector<sp606::Param>> effects; };      // names, ranges and texts, once an update is loaded
    using Names606 = std::shared_ptr<const Info606>;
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
    // Accepts a zip of an SP-303, SP-404, SP-606 or SP-808 update, a folder, or one of the update's own files. Returns an error or an
    // empty string; "loaded" says which machine the files were for.
    juce::String loadFirmware(const juce::File&, bool remember = true, int* loaded = nullptr);
    bool hasFirmware(int m) const { return ready[m].load(); }
    int currentMachine() const { return mode606->load() > 0.5f ? m606 : mode404->load() > 0.5f ? m404 : machine->load() > 0.5f ? m808 : m303; }
    int currentPatch() const { return int(patch->load() + 0.5f); }
    int currentEffect606() const { return int(effect606->load() + 0.5f); }
    Names606 names606() const { const juce::SpinLock::ScopedLockType g(listLock); return info606; }
    Patches patches() const { const juce::SpinLock::ScopedLockType g(listLock); return list; }
private:
    Patches list; mutable juce::SpinLock listLock; std::atomic<float>*patch = nullptr, *effect606 = nullptr; Names606 info606;      // used by parameter text, so built before "state"
public:
    juce::AudioProcessorValueTreeState state;
private:
    struct Rig { sp303::Firmware fw; std::unique_ptr<sp303::Engine> engine; };
    std::unique_ptr<Rig> rig; juce::SpinLock lock; std::atomic<bool> ready[kMachines]{};
    struct Rig808 { sp808::Firmware fw; std::unique_ptr<sp808::Engine> engine; };
    std::unique_ptr<Rig808> rig808;
    struct Rig404 { sp404::Firmware fw; std::unique_ptr<sp404::Engine> engine; };
    std::unique_ptr<Rig404> rig404; std::atomic<float>*mode404 = nullptr, *effect404 = nullptr; int active404 = -1;
    struct Rig606 { Names606 info; std::unique_ptr<sp606::Engine> engine; };
    std::unique_ptr<Rig606> rig606; std::atomic<float>*mode606 = nullptr, *param606[sp606::kMaxParams]{}; std::atomic<bool> params606Set{false}, forceParams606{true}; std::atomic<int> paramsOf606{-1}; int active606 = -1; float seen606[sp606::kMaxParams]{}; void update606();
    std::atomic<float>*machine = nullptr, *macro[6]{}; std::atomic<bool> restoring{false}, macrosSet{false}, forceMacros{true}; std::atomic<int> knobPatch{-1}; int activePatch = -1, activeMachine = -1; float macroSeen[6]{};
    void parameterChanged(const juce::String&, float) override; void handleAsyncUpdate() override; void update808(); juce::AudioProcessorValueTreeState::ParameterLayout layout();
    std::atomic<float>*effect, *knob[3], *inGain, *outGain; juce::RangedAudioParameter* bypass;
    int activeEffect = -1; double rate = 44100; sp303::Resampler down, up; bool resample = false;
    std::vector<float> fifoL, fifoR, dryL, dryR; size_t rd = 0, wr = 0, dryPos = 0; int latency = 0;
    float gIn = 1, gOut = 1, mix = 1;
    void resetStreams(); void runEngine(float& l, float& r);
    static juce::PropertiesFile::Options options();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxProcessor)
};
