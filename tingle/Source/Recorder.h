#pragma once
#include "LoopbackCapture.h"
#include "SampleData.h"

// Records up to maxSeconds of stereo audio from the computer's output or the plugin's input.
class Recorder
{
public:
    enum class Source { computer, pluginInput };
    static constexpr double maxSeconds = 60.0;

    void start (Source, double hostSampleRate);          // message thread
    SampleData::Ptr stop (const juce::String& credit);   // message thread; null if nothing was heard
    void pushInput (const juce::AudioBuffer<float>&);    // audio thread

    bool isRecording() const noexcept { return recording; }
    bool isRecordingComputer() const noexcept { return recording && source == Source::computer; }
    bool isFull() const noexcept      { return recording && written.load() >= buffer.getNumSamples(); }
    double seconds() const noexcept   { return written.load() / rate; }
    float takePeak() noexcept         { return peak.exchange (0.0f); }
    juce::String error();

    // For drawing while recording (message thread).
    const juce::AudioBuffer<float>& getBuffer() const noexcept { return buffer; }
    int getNumWritten() const noexcept { return written.load(); }

private:
    template <typename Read> void append (int frames, Read&&);

    std::unique_ptr<LoopbackCapture> loopback;
    juce::AudioBuffer<float> buffer;
    juce::SpinLock writeLock;
    std::atomic<bool> recording { false };
    std::atomic<int> written { 0 };
    std::atomic<float> peak { 0 };
    std::atomic<Source> source { Source::computer };
    std::atomic<double> rate { 48000.0 };
};
