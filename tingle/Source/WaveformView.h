#pragma once
#include "PluginProcessor.h"

// Shows the recording, its start and end handles, the grain position, and each grain as it sounds.
class WaveformView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit WaveformView (TingleProcessor&);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void rebuild();
    const char* hitTestParam (float x) const;
    float value (const char* id) const;
    void paintWave (juce::Graphics&, const std::vector<float>& peaks, size_t used, juce::Colour) const;

    TingleProcessor& proc;
    int revision = -1;
    std::vector<float> peaks, live;
    size_t liveDone = 0;
    bool wasRecording = false;
    const char* dragging = nullptr;
    struct Petal { float x, age; };
    std::vector<Petal> petals;
};
