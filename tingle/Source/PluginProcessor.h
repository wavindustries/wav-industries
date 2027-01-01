#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Recorder.h"
#include "YouTubeFinder.h"

class TingleProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    TingleProcessor();
    ~TingleProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Tingle"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Sample handling (message thread, except setSample which may be called from any non-audio thread)
    void setSample (SampleData::Ptr);
    SampleData::Ptr getSample() const;
    int getSampleRevision() const noexcept { return revision; }
    void normalise();
    bool loadFile (const juce::File&);

    void startRecording (Recorder::Source);
    void stopRecording();
    bool inputIsConnected() const { return getBusCount (true) > 0 && getBus (true, 0)->isEnabled() && getTotalNumInputChannels() > 0; }

    juce::String status;                                  // last message for the user
    std::optional<YouTubeFinder::Video> currentVideo;     // credited on recordings of computer audio

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboard;
    juce::PropertiesFile settings;                        // per user, never saved in a project
    Recorder recorder;
    Engine engine;
    YouTubeFinder finder;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void timerCallback() override;
    EngineParams readParams() const;

    juce::SpinLock sampleLock;                 // guards shared and active
    SampleData::Ptr shared;
    const SampleData* active = nullptr;        // what the audio thread is using
    juce::CriticalSection retainLock;
    juce::ReferenceCountedArray<SampleData> retained;   // so nothing is ever freed on the audio thread
    std::atomic<int> revision { 0 };
    std::atomic<bool> wasMuted { false };
};
