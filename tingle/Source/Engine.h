#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "SampleData.h"

struct EngineParams
{
    bool  grains = true, loop = true;
    float start = 0, end = 1;              // region, 0..1 of the sample
    float position = 0.25f, spray = 0.1f;  // 0..1 of the region
    float sizeMs = 120, density = 20, scan = 0, pitchSpray = 0, reverse = 0, width = 0.6f;
    float tune = 0; int root = 60;
    float attack = 0.02f, decay = 0.2f, sustain = 1, release = 0.4f;
    float cutoff = 20000, resonance = 0, space = 0.15f, levelDb = 0;
};

class Engine
{
public:
    static constexpr int numVoices = 8, maxGrains = 64;

    Engine();
    void prepare (double sampleRate, int blockSize);
    void setSample (const SampleData*);                 // audio thread only
    void setParams (const EngineParams& p) noexcept     { params = p; }
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    void silence();

    // Audio thread pushes the position of each new grain, the editor pops them for drawing.
    bool popGrain (float& normalisedPosition);

private:
    class Voice;
    struct Sound : juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };
    void pushGrain (float normalisedPosition);

    juce::Synthesiser synth;
    const SampleData* sample = nullptr;
    EngineParams params;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::Reverb reverb;
    juce::SmoothedValue<float> gain, cutoff;
    juce::AbstractFifo grainFifo { 256 };
    std::array<float, 256> grainPositions {};
};
