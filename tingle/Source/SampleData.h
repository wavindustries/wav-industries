#pragma once
#include <juce_audio_formats/juce_audio_formats.h>

// An immutable piece of recorded audio, always stereo, shared between threads.
struct SampleData : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;

    SampleData (juce::AudioBuffer<float> b, double rate, juce::String sourceCredit)
        : audio (std::move (b)), sampleRate (rate), credit (std::move (sourceCredit)) {}

    const juce::AudioBuffer<float> audio;
    const double sampleRate;
    const juce::String credit;   // where it came from, kept for attribution

    int length() const noexcept { return audio.getNumSamples(); }

    juce::MemoryBlock toFlac() const
    {
        const juce::ScopedLock sl (flacLock);
        if (flac.isEmpty())
        {
            juce::FlacAudioFormat format;
            write (format, std::make_unique<juce::MemoryOutputStream> (flac, false));
        }
        return flac;
    }

    bool writeWav (const juce::File& file) const
    {
        file.deleteFile();
        auto stream = file.createOutputStream();
        if (stream == nullptr) return false;
        juce::WavAudioFormat format;
        return write (format, std::move (stream));
    }

    static Ptr fromReader (std::unique_ptr<juce::AudioFormatReader> reader, const juce::String& credit, double maxSeconds)
    {
        if (reader == nullptr || reader->lengthInSamples < 2 || reader->sampleRate <= 0) return {};
        const auto n = (int) juce::jmin ((double) reader->lengthInSamples, maxSeconds * reader->sampleRate);
        juce::AudioBuffer<float> b (2, n);
        reader->read (&b, 0, n, 0, true, true);
        return new SampleData (std::move (b), reader->sampleRate, credit);
    }

    static Ptr fromFlac (const juce::MemoryBlock& data, const juce::String& credit, double maxSeconds)
    {
        juce::FlacAudioFormat format;
        return fromReader (std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (new juce::MemoryInputStream (data, false), true)),
                           credit, maxSeconds);
    }

private:
    bool write (juce::AudioFormat& format, std::unique_ptr<juce::OutputStream> stream) const
    {
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (sampleRate)
                                                          .withNumChannels (2)
                                                          .withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, length());
    }

    mutable juce::CriticalSection flacLock;
    mutable juce::MemoryBlock flac;
};
