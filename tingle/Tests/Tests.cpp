// Checks the sound engine, recorder, project recall format and YouTube response handling.
#include <iostream>
#include "../Source/Engine.h"
#include "../Source/Recorder.h"
#include "../Source/YouTubeFinder.h"

static int failures = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n"; if (! ok) ++failures; }

static SampleData::Ptr sine (double hz, double rate, double secs)
{
    juce::AudioBuffer<float> b (2, (int) (rate * secs));
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
    return new SampleData (std::move (b), rate, "test");
}

static double pitch (const juce::AudioBuffer<float>& b, int from, double rate)
{
    int n = 0, first = -1, last = 0;
    for (int i = from + 1; i < b.getNumSamples(); ++i)
        if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) { if (first < 0) first = i; last = i; ++n; }
    return n > 1 ? (n - 1) * rate / (last - first) : 0;
}

static juce::AudioBuffer<float> play (const EngineParams& p, const SampleData& s, int note, double rate, double secs, double offAt = 1e9)
{
    Engine e;
    e.setParams (p);
    e.prepare (rate, 256);
    e.setSample (&s);
    juce::AudioBuffer<float> out (2, (int) (rate * secs)), block (2, 256);
    out.clear();
    bool off = false;
    for (int at = 0; at + 256 <= out.getNumSamples(); at += 256)
    {
        juce::MidiBuffer m;
        if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        if (! off && at / rate >= offAt) { m.addEvent (juce::MidiMessage::noteOff (1, note), 0); off = true; }
        e.render (block, m);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, at, block, c, 0, 256);
    }
    return out;
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;
    EngineParams p;
    p.space = 0; p.attack = 0.001f; p.width = 0; p.grains = false;
    const auto s = sine (440, 44100, 1.0);

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto hz = pitch (play (p, *s, 60, rate, 0.8), (int) (0.05 * rate), rate);
        check (std::abs (hz - 440) < 1.5, "sampler root plays 440 Hz at " + juce::String (rate) + ": " + juce::String (hz, 2));
        const auto up = pitch (play (p, *s, 72, rate, 0.4), (int) (0.05 * rate), rate);
        check (std::abs (up - 880) < 3, "an octave up plays 880 Hz: " + juce::String (up, 2));
    }

    auto looped = play (p, *s, 60, 44100, 3.0);
    check (looped.getRMSLevel (0, 110000, 15000) > 0.1f, "loop keeps sounding");
    float jump = 0;
    for (int i = 200; i < 130000; ++i) jump = juce::jmax (jump, std::abs (looped.getSample (0, i) - looped.getSample (0, i - 1)));
    check (jump < 0.06f, "loop has no clicks, biggest step " + juce::String (jump, 4));
    p.loop = false;
    check (play (p, *s, 60, 44100, 3.0).getMagnitude (60000, 60000) < 1e-4f, "one-shot ends");
    p.loop = true;
    check (play (p, *s, 60, 44100, 3.0, 0.5).getMagnitude (80000, 40000) < 1e-3f, "note off releases to silence");

    p.grains = true; p.spray = 0; p.sizeMs = 200; p.density = 30;
    auto g = play (p, *s, 60, 48000, 2.0);
    check (g.getRMSLevel (0, 20000, 60000) > 0.05f, "grains sound, rms " + juce::String (g.getRMSLevel (0, 20000, 60000), 3));
    check (g.getMagnitude (0, g.getNumSamples()) < 1.5f, "grains stay in range, peak " + juce::String (g.getMagnitude (0, g.getNumSamples()), 3));

    // Push everything at once: extreme settings must stay finite.
    juce::Random r (7);
    bool finite = true;
    float worst = 0;
    for (int t = 0; t < 60; ++t)
    {
        EngineParams x;
        x.grains = r.nextBool(); x.loop = r.nextBool(); x.start = r.nextFloat(); x.end = r.nextFloat(); x.position = r.nextFloat(); x.spray = r.nextFloat();
        x.sizeMs = 10 + 490 * r.nextFloat(); x.density = 1 + 99 * r.nextFloat(); x.scan = r.nextFloat() * 4 - 2; x.pitchSpray = 12 * r.nextFloat();
        x.reverse = r.nextFloat(); x.width = r.nextFloat(); x.tune = r.nextFloat() * 48 - 24; x.cutoff = 40 + 19960 * r.nextFloat(); x.resonance = r.nextFloat(); x.space = r.nextFloat();
        const auto o = play (x, *s, 24 + r.nextInt (80), 48000, 0.5);
        for (int i = 0; i < o.getNumSamples(); ++i) finite = finite && std::isfinite (o.getSample (0, i)) && std::isfinite (o.getSample (1, i));
        worst = juce::jmax (worst, o.getMagnitude (0, o.getNumSamples()));
    }
    check (finite, "60 random patches stay finite, worst peak " + juce::String (worst, 2));

    {
        Engine e; EngineParams x; x.sizeMs = 500; x.density = 100; e.setParams (x); e.prepare (48000, 256); e.setSample (s.get());
        juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer m;
        for (int i = 0; i < 8; ++i) m.addEvent (juce::MidiMessage::noteOn (1, 48 + i * 3, 1.0f), 0);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 48000 * 5 / 256; ++i) { e.render (b, m); m.clear(); }
        const auto load = (juce::Time::getMillisecondCounterHiRes() - t0) / 5000.0 * 100;
        check (load < 60, "heaviest patch, 8 voices of 50 grains, uses " + juce::String (load, 1) + "% of one core");
    }

    const auto flac = s->toFlac();
    const auto back = SampleData::fromFlac (flac, "c", 61);
    bool same = back != nullptr && back->length() == s->length() && back->sampleRate == s->sampleRate;
    for (int i = 0; same && i < s->length(); ++i) same = std::abs (back->audio.getSample (0, i) - s->audio.getSample (0, i)) < 1e-5f;
    check (same, "recording survives saving and reopening");

    Recorder rec;
    rec.start (Recorder::Source::pluginInput, 44100);
    juce::AudioBuffer<float> quiet (2, 22050), loud (s->audio);
    quiet.clear(); loud.applyGain (3.0f);
    rec.pushInput (quiet); rec.pushInput (loud); rec.pushInput (quiet);
    const auto got = rec.stop ("credit");
    check (got != nullptr && std::abs (got->length() - 44100 - 882) < 20, "recorder trims silence: " + juce::String (got ? got->length() : 0));
    check (got != nullptr && got->audio.getMagnitude (0, got->length()) <= 1.0001f, "recorder prevents clipping");
    rec.start (Recorder::Source::pluginInput, 44100);
    for (int i = 0; i < 70; ++i) rec.pushInput (loud);
    check (rec.isFull() && rec.stop ({})->length() == 60 * 44100, "recorder stops at 60 seconds");
    rec.start (Recorder::Source::pluginInput, 44100); rec.pushInput (quiet);
    check (rec.stop ({}) == nullptr, "silence isn't kept");

    juce::String err;
    auto v = YouTubeFinder::parse (R"({"items":[{"id":{"kind":"youtube#video","videoId":"abcDEF123-_"},"snippet":{"title":"Rain &amp; &quot;tapping&quot;","channelTitle":"It&#39;s quiet"}},{"id":{"videoId":"bad/../id"}},{"id":{"channelId":"x"}}]})", err);
    check (v.size() == 1 && v[0].title == "Rain & \"tapping\"" && v[0].channel == "It's quiet" && err.isEmpty(), "YouTube results are read and cleaned");
    YouTubeFinder::parse (R"({"error":{"code":400,"message":"API key not valid. Please pass a valid API key."}})", err);
    check (err.contains ("API key"), "bad key is explained");
    err.clear(); YouTubeFinder::parse (R"({"error":{"code":403,"message":"The request cannot be completed because you have exceeded your quota."}})", err);
    check (err.contains ("used up"), "quota is explained");
    err.clear(); YouTubeFinder::parse ("", err);
    check (err.contains ("connection"), "no connection is explained");

    // Needs something playing 1 kHz on the default output: TingleTests --computer-audio
    if (argc > 1 && juce::String (argv[1]) == "--computer-audio")
    {
        rec.start (Recorder::Source::computer, 44100);
        juce::Thread::sleep (2000);
        const auto error = rec.error();
        const auto c = rec.stop ({});
        check (c != nullptr && error.isEmpty(), "computer audio recorded " + error);
        if (c != nullptr) { const auto hz = pitch (c->audio, 4800, 48000); check (std::abs (hz - 1000) < 2, "computer audio pitch " + juce::String (hz, 2)); }
    }
    std::cout << (failures ? "FAILED\n" : "All passed\n");
    return failures ? 1 : 0;
}
