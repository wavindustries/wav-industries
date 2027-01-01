#include "Engine.h"

namespace
{
    constexpr int windowSize = 1024;

    const std::array<float, windowSize + 2>& hann()
    {
        static const auto table = []
        {
            std::array<float, windowSize + 2> t {};
            for (int i = 0; i < windowSize + 2; ++i)
                t[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) juce::jmin (i, windowSize) / (float) windowSize);
            return t;
        }();
        return table;
    }

    // 4-point Hermite interpolation; silence outside the sample.
    inline float readAt (const float* d, int n, double pos) noexcept
    {
        if (pos < 0 || pos > n - 1) return 0;
        const int i = (int) pos;
        const float f = (float) (pos - i);
        const float a = d[juce::jmax (0, i - 1)], b = d[i], c = d[juce::jmin (n - 1, i + 1)], e = d[juce::jmin (n - 1, i + 2)];
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
}

class Engine::Voice : public juce::SynthesiserVoice
{
public:
    explicit Voice (Engine& e) : engine (e) {}

    bool canPlaySound (juce::SynthesiserSound*) override { return true; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int wheel) override
    {
        if (engine.sample == nullptr || engine.sample->length() < 2) { clearCurrentNote(); return; }
        midiNote = note;
        level = 0.25f + 0.75f * velocity;
        pitchWheelMoved (wheel);
        phase = 0;
        scanned = 0;
        untilNextGrain = 0;
        for (auto& g : grains) g.active = false;
        adsr.reset();
        adsr.setSampleRate (getSampleRate());
        updateEnvelope();
        adsr.noteOn();
    }

    void stopNote (float, bool tailOff) override
    {
        if (tailOff) { adsr.noteOff(); return; }
        adsr.reset();
        clearCurrentNote();
    }

    void pitchWheelMoved (int v) override { bend = (float) (v - 8192) / 8192.0f * 2.0f; }
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int startSample, int num) override
    {
        if (! isVoiceActive() || engine.sample == nullptr) return;
        const auto& p = engine.params;
        const auto& s = *engine.sample;
        updateEnvelope();

        const int n = s.length();
        const double regionStart = juce::jmin (p.start, p.end) * (n - 1);
        const double regionLen = juce::jmax (32.0, std::abs (p.end - p.start) * (double) (n - 1));
        const double nativeRate = s.sampleRate / getSampleRate();
        const double rate = nativeRate * std::exp2 ((midiNote - p.root + p.tune + bend) / 12.0);

        auto* l = out.getWritePointer (0);
        auto* r = out.getWritePointer (1);

        for (int i = startSample; i < startSample + num; ++i)
        {
            const float env = adsr.getNextSample() * level;
            float a = 0, b = 0;
            bool alive = true;

            if (p.grains) renderGrains (p, s, regionStart, regionLen, nativeRate, rate, a, b);
            else          alive = renderSampler (p, s, regionStart, regionLen, rate, a, b);

            l[i] += a * env;
            r[i] += b * env;

            if (! alive || ! adsr.isActive()) { adsr.reset(); clearCurrentNote(); break; }
        }
    }

private:
    struct Grain { bool active = false; double pos = 0, inc = 1; int age = 0, length = 1; float left = 1, right = 1; };

    void updateEnvelope()
    {
        const auto& p = engine.params;
        adsr.setParameters ({ p.attack, p.decay, p.sustain, p.release });
    }

    bool renderSampler (const EngineParams& p, const SampleData& s, double start, double len, double rate, float& a, float& b)
    {
        const bool backwards = p.reverse > 0.5f;
        const double fade = juce::jmin (0.02 * s.sampleRate, len * 0.25);

        const auto read = [&] (double ph, float g)
        {
            const double pos = start + (backwards ? len - ph : ph);
            a += g * readAt (s.audio.getReadPointer (0), s.length(), pos);
            b += g * readAt (s.audio.getReadPointer (1), s.length(), pos);
        };

        if (phase >= len)
        {
            if (! p.loop) return false;
            phase = fade + std::fmod (phase - len, juce::jmax (1.0, len - fade));
        }

        // The last stretch of a loop crossfades into its beginning, so loops never click.
        const double intoFade = phase - (len - fade);
        if (intoFade > 0)
        {
            const float x = (float) (intoFade / fade);
            read (phase, p.loop ? std::cos (x * juce::MathConstants<float>::halfPi) : 1.0f - x);
            if (p.loop) read (intoFade, std::sin (x * juce::MathConstants<float>::halfPi));
        }
        else read (phase, 1.0f);

        phase += rate;
        return true;
    }

    void renderGrains (const EngineParams& p, const SampleData& s, double start, double len,
                       double nativeRate, double rate, float& a, float& b)
    {
        if (--untilNextGrain <= 0)
        {
            spawn (p, s, start, len, rate);
            const double interval = getSampleRate() / juce::jmax (0.1f, p.density);
            untilNextGrain = juce::jmax (1, (int) (interval * (0.75 + 0.5 * random.nextDouble())));
        }
        scanned += p.scan * nativeRate;

        const auto& w = hann();
        const auto* dl = s.audio.getReadPointer (0);
        const auto* dr = s.audio.getReadPointer (1);
        for (auto& g : grains)
        {
            if (! g.active) continue;
            const float wp = (float) g.age / (float) g.length * windowSize;
            const int wi = (int) wp;
            const float win = w[(size_t) wi] + (wp - (float) wi) * (w[(size_t) wi + 1] - w[(size_t) wi]);
            a += win * g.left  * readAt (dl, s.length(), g.pos);
            b += win * g.right * readAt (dr, s.length(), g.pos);
            g.pos += g.inc;
            if (++g.age >= g.length) g.active = false;
        }
    }

    void spawn (const EngineParams& p, const SampleData& s, double start, double len, double rate)
    {
        auto g = std::find_if (grains.begin(), grains.end(), [] (const Grain& x) { return ! x.active; });
        if (g == grains.end()) return;

        const auto bipolar = [this] { return random.nextDouble() * 2.0 - 1.0; };
        g->length = juce::jmax (32, (int) (p.sizeMs * 0.001 * getSampleRate()));
        g->inc = rate * std::exp2 (bipolar() * p.pitchSpray / 12.0);

        double offset = std::fmod (p.position * len + scanned + bipolar() * p.spray * 0.5 * len, len);
        if (offset < 0) offset += len;

        // Keep the whole grain inside the recording so it never runs off the end into silence.
        const double span = g->inc * g->length;
        double pos = juce::jlimit (0.0, juce::jmax (0.0, (double) s.length() - 1 - span), start + offset);
        engine.pushGrain ((float) (pos / s.length()));
        if (random.nextFloat() < p.reverse) { pos = juce::jmin (pos + span, (double) s.length() - 1); g->inc = -g->inc; }

        const float pan = (float) bipolar() * p.width;
        const float overlap = juce::jmin ((float) maxGrains, p.density * p.sizeMs * 0.001f);
        const float g0 = 1.0f / std::sqrt (juce::jmax (1.0f, overlap * 0.5f));
        g->left  = g0 * std::sqrt (1.0f - pan);
        g->right = g0 * std::sqrt (1.0f + pan);
        g->pos = pos;
        g->age = 0;
        g->active = true;
    }

    Engine& engine;
    juce::ADSR adsr;
    juce::Random random;
    std::array<Grain, maxGrains> grains;
    int midiNote = 60, untilNextGrain = 0;
    float level = 1, bend = 0;
    double phase = 0, scanned = 0;
};

Engine::Engine()
{
    hann();
    synth.addSound (new Sound());
    for (int i = 0; i < numVoices; ++i) synth.addVoice (new Voice (*this));
    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
}

void Engine::prepare (double sampleRate, int blockSize)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    filter.prepare ({ sampleRate, (juce::uint32) juce::jmax (1, blockSize), 2 });
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    gain.reset (sampleRate, 0.03);
    cutoff.reset (sampleRate, 0.03);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (params.levelDb, -60.0f));
    cutoff.setCurrentAndTargetValue (params.cutoff);
}

void Engine::setSample (const SampleData* s)
{
    if (s == sample) return;
    synth.allNotesOff (0, false);
    sample = s;
}

void Engine::silence()
{
    synth.allNotesOff (0, false);
    reverb.reset();
    filter.reset();
}

void Engine::render (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    buffer.clear();
    synth.renderNextBlock (buffer, midi, 0, n);

    const float nyquistLimit = (float) synth.getSampleRate() * 0.45f;
    cutoff.setTargetValue (juce::jlimit (20.0f, nyquistLimit, params.cutoff));
    gain.setTargetValue (juce::Decibels::decibelsToGain (params.levelDb, -60.0f));
    filter.setResonance (0.707f + params.resonance * 7.0f);
    const float trim = 1.0f / (1.0f + params.resonance * 1.5f);   // resonance adds level, so make room for it

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        if ((i & 15) == 0) filter.setCutoffFrequency (juce::jlimit (20.0f, nyquistLimit, cutoff.skip (juce::jmin (16, n - i))));
        l[i] = filter.processSample (0, l[i] * trim);
        r[i] = filter.processSample (1, r[i] * trim);
    }

    juce::Reverb::Parameters rp;
    rp.roomSize = 0.82f; rp.damping = 0.45f; rp.width = 1.0f;
    rp.wetLevel = params.space * 0.5f;
    rp.dryLevel = (1.0f - params.space * 0.5f) * 0.5f;   // juce::Reverb doubles the dry level
    reverb.setParameters (rp);
    reverb.processStereo (l, r, n);

    for (int i = 0; i < n; ++i)
    {
        const float g = gain.getNextValue();
        l[i] *= g;
        r[i] *= g;
    }
}

void Engine::pushGrain (float x)
{
    const auto w = grainFifo.write (1);
    if (w.blockSize1 > 0) grainPositions[(size_t) w.startIndex1] = x;
}

bool Engine::popGrain (float& x)
{
    const auto r = grainFifo.read (1);
    if (r.blockSize1 == 0) return false;
    x = grainPositions[(size_t) r.startIndex1];
    return true;
}
