#include "Recorder.h"

void Recorder::start (Source s, double hostSampleRate)
{
    if (recording) return;
    source = s;
    rate = s == Source::computer ? LoopbackCapture::sampleRate : hostSampleRate;
    buffer.setSize (2, (int) (maxSeconds * rate));
    buffer.clear();
    written = 0;
    peak = 0;
    loopback.reset();
    recording = true;

    if (s == Source::computer)
    {
        loopback = LoopbackCapture::create();
        loopback->start ([this] (const float* d, int frames)
        {
            const juce::SpinLock::ScopedLockType sl (writeLock);
            append (frames, [d] (int ch, int i) { return d[i * 2 + ch]; });
        });
    }
}

void Recorder::pushInput (const juce::AudioBuffer<float>& in)
{
    if (! recording || source != Source::pluginInput || in.getNumChannels() == 0) return;
    const juce::SpinLock::ScopedTryLockType sl (writeLock);
    if (! sl.isLocked()) return;
    const float* chans[] { in.getReadPointer (0), in.getReadPointer (juce::jmin (1, in.getNumChannels() - 1)) };
    append (in.getNumSamples(), [&] (int ch, int i) { return chans[ch][i]; });
}

template <typename Read>
void Recorder::append (int frames, Read&& read)
{
    if (! recording) return;
    const int at = written.load();
    frames = juce::jmin (frames, buffer.getNumSamples() - at);
    float top = peak.load();
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* d = buffer.getWritePointer (ch, 0) + at;
        for (int i = 0; i < frames; ++i)
        {
            const float x = read (ch, i);
            d[i] = std::isfinite (x) ? x : 0.0f;
            top = juce::jmax (top, std::abs (d[i]));
        }
    }
    peak = top;
    written = at + juce::jmax (0, frames);
}

SampleData::Ptr Recorder::stop (const juce::String& credit)
{
    if (! recording) return {};
    recording = false;
    if (loopback != nullptr) loopback->stop();
    { const juce::SpinLock::ScopedLockType sl (writeLock); }   // let a write in progress finish

    // Trim the silence before the sound starts and after it ends.
    const auto audible = [this] (int i) { return std::abs (buffer.getSample (0, i)) > 0.0003f || std::abs (buffer.getSample (1, i)) > 0.0003f; };
    int first = 0, last = written.load() - 1;
    while (first <= last && ! audible (first)) ++first;
    while (last > first && ! audible (last)) --last;
    const int pad = (int) (0.01 * rate);
    first = juce::jmax (0, first - pad);
    last = juce::jmin (written.load() - 1, last + pad);

    SampleData::Ptr result;
    if (const int n = last - first + 1; n > pad * 3)
    {
        juce::AudioBuffer<float> cut (2, n);
        for (int ch = 0; ch < 2; ++ch) cut.copyFrom (ch, 0, buffer, ch, first, n);
        if (const float top = cut.getMagnitude (0, n); top > 1.0f) cut.applyGain (1.0f / top);
        result = new SampleData (std::move (cut), rate, credit);
    }
    return result;
}

juce::String Recorder::error() { return loopback != nullptr ? juce::String (loopback->error()) : juce::String(); }
