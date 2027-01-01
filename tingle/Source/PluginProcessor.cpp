#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout TingleProcessor::layout()
{
    APVTS::ParameterLayout l;
    const auto add = [&l] (const char* id, const char* name, juce::NormalisableRange<float> range, float def,
                           std::function<juce::String (float, int)> text, std::function<float (const juce::String&)> parse)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def,
               juce::AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text)).withValueFromStringFunction (std::move (parse))));
    };
    const auto skewed = [] (float lo, float hi, float mid) { juce::NormalisableRange<float> r (lo, hi); r.setSkewForCentre (mid); return r; };
    const auto number = [] (const juce::String& s) { return s.retainCharacters ("-.0123456789").getFloatValue(); };
    const auto pct = [] (float v, int) { return juce::String (juce::roundToInt (v * 100)) + "%"; };
    const auto unpct = [number] (const juce::String& s) { return number (s) / 100.0f; };
    const auto secs = [] (float v, int) { return v < 1 ? juce::String (juce::roundToInt (v * 1000)) + " ms" : juce::String (v, 2) + " s"; };
    const auto unsecs = [number] (const juce::String& s) { return s.contains ("ms") ? number (s) / 1000.0f : number (s); };
    const auto unit = [] (const char* u, int places) { return [=] (float v, int) { return (places == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, places)) + u; }; };

    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "mode", 1 }, "Mode", juce::StringArray { "Sampler", "Grains" }, 1));
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "loop", 1 }, "Loop", true));
    add ("start", "Start", { 0, 1 }, 0, pct, unpct);
    add ("end", "End", { 0, 1 }, 1, pct, unpct);
    add ("position", "Position", { 0, 1 }, 0.25f, pct, unpct);
    add ("spray", "Spray", { 0, 1 }, 0.1f, pct, unpct);
    add ("size", "Grain size", skewed (10, 500, 110), 120, unit (" ms", 0), number);
    add ("density", "Density", skewed (1, 100, 20), 20, unit ("/s", 0), number);
    add ("scan", "Scan", { -2, 2, 0.01f }, 0, unit ("x", 2), number);
    add ("pitchspray", "Pitch spray", skewed (0, 12, 2), 0, unit (" st", 1), number);
    add ("reverse", "Reverse", { 0, 1 }, 0, pct, unpct);
    add ("width", "Width", { 0, 1 }, 0.6f, pct, unpct);
    add ("tune", "Tune", { -24, 24, 0.01f }, 0, unit (" st", 2), number);
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "root", 1 }, "Root note", 24, 96, 60,
           juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return juce::MidiMessage::getMidiNoteName (v, true, true, 3); })
               .withValueFromStringFunction ([] (const juce::String& s)
               {
                   for (int i = 24; i <= 96; ++i) if (juce::MidiMessage::getMidiNoteName (i, true, true, 3).equalsIgnoreCase (s.trim())) return i;
                   return juce::jlimit (24, 96, s.getIntValue());
               })));
    add ("attack", "Attack", skewed (0.001f, 5, 0.3f), 0.02f, secs, unsecs);
    add ("decay", "Decay", skewed (0.005f, 5, 0.5f), 0.2f, secs, unsecs);
    add ("sustain", "Sustain", { 0, 1 }, 1, pct, unpct);
    add ("release", "Release", skewed (0.005f, 8, 0.8f), 0.4f, secs, unsecs);
    add ("cutoff", "Cutoff", skewed (40, 20000, 1200), 20000,
         [] (float v, int) { return v < 1000 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000, 1) + " kHz"; },
         [number] (const juce::String& s) { return number (s) * (s.containsIgnoreCase ("k") ? 1000.0f : 1.0f); });
    add ("resonance", "Resonance", { 0, 1 }, 0, pct, unpct);
    add ("space", "Space", { 0, 1 }, 0.15f, pct, unpct);
    add ("level", "Level", { -48, 12, 0.1f }, 0, unit (" dB", 1), number);
    return l;
}

static juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Tingle";
    o.folderName = "wav industries";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

TingleProcessor::TingleProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), false)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "Tingle", layout()),
      settings (settingsOptions())
{
    startTimerHz (10);
}

TingleProcessor::~TingleProcessor() { stopTimer(); recorder.stop ({}); }

void TingleProcessor::prepareToPlay (double rate, int block)
{
    engine.setParams (readParams());
    engine.prepare (rate, block);
}

bool TingleProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

EngineParams TingleProcessor::readParams() const
{
    const auto v = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
    EngineParams p;
    p.grains = v ("mode") > 0.5f;      p.loop = v ("loop") > 0.5f;
    p.start = v ("start");             p.end = v ("end");
    p.position = v ("position");       p.spray = v ("spray");
    p.sizeMs = v ("size");             p.density = v ("density");
    p.scan = v ("scan");               p.pitchSpray = v ("pitchspray");
    p.reverse = v ("reverse");         p.width = v ("width");
    p.tune = v ("tune");               p.root = (int) v ("root");
    p.attack = v ("attack");           p.decay = v ("decay");
    p.sustain = v ("sustain");         p.release = v ("release");
    p.cutoff = v ("cutoff");           p.resonance = v ("resonance");
    p.space = v ("space");             p.levelDb = v ("level");
    return p;
}

void TingleProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (const int ins = getTotalNumInputChannels(); ins > 0)
    {
        const juce::AudioBuffer<float> in (buffer.getArrayOfWritePointers(), juce::jmin (ins, buffer.getNumChannels()), n);
        recorder.pushInput (in);
    }
    keyboard.processNextMidiBuffer (midi, 0, n, true);

    {
        const juce::SpinLock::ScopedTryLockType sl (sampleLock);
        if (sl.isLocked() && active != shared.get())
        {
            active = shared.get();
            engine.setSample (active);
        }
    }

    // Stay quiet while sampling the computer, so the synth never records itself.
    const bool mute = recorder.isRecordingComputer();
    if (mute)
    {
        if (! wasMuted) engine.silence();
        buffer.clear();
    }
    else if (buffer.getNumChannels() >= 2)
    {
        engine.setParams (readParams());
        engine.render (buffer, midi);
    }
    else buffer.clear();
    wasMuted = mute;
}

void TingleProcessor::setSample (SampleData::Ptr s)
{
    {
        const juce::ScopedLock rl (retainLock);
        if (s != nullptr) retained.add (s);
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        shared = s;          // the previous one is still held by retained
    }
    ++revision;
}

SampleData::Ptr TingleProcessor::getSample() const
{
    const juce::ScopedLock rl (retainLock);
    return shared;           // only written while retainLock is held
}

void TingleProcessor::timerCallback()
{
    {
        const juce::ScopedLock rl (retainLock);
        const SampleData* inUse;
        { const juce::SpinLock::ScopedLockType sl (sampleLock); inUse = active; }
        for (int i = retained.size(); --i >= 0;)
            if (auto* s = retained.getObjectPointerUnchecked (i); s != inUse && s != shared.get())
                retained.remove (i);
    }

    if (! recorder.isRecording()) return;
    if (const auto e = recorder.error(); e.isNotEmpty()) { stopRecording(); status = e; }
    else if (recorder.isFull()) { stopRecording(); }
}

void TingleProcessor::startRecording (Recorder::Source source)
{
    if (source == Recorder::Source::pluginInput && ! inputIsConnected())
    {
        status = "No input is connected. Enable Tingle's side-chain input in your DAW and route a track to it.";
        return;
    }
    status.clear();
    recorder.start (source, getSampleRate() > 0 ? getSampleRate() : 44100.0);
}

void TingleProcessor::stopRecording()
{
    if (! recorder.isRecording()) return;
    juce::String credit;
    if (recorder.isRecordingComputer() && currentVideo)
        credit = currentVideo->title + " by " + currentVideo->channel + ", https://youtu.be/" + currentVideo->id;

    if (auto s = recorder.stop (credit)) { setSample (s); status.clear(); }
    else status = "Nothing was heard. Make sure the sound is playing, then record again.";
}

void TingleProcessor::normalise()
{
    auto s = getSample();
    if (s == nullptr) return;
    const float top = s->audio.getMagnitude (0, s->length());
    if (top < 1.0e-5f) return;
    juce::AudioBuffer<float> b (s->audio);
    b.applyGain (0.95f / top);
    setSample (new SampleData (std::move (b), s->sampleRate, s->credit));
}

bool TingleProcessor::loadFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto s = SampleData::fromReader (std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (file)),
                                     file.getFileName(), Recorder::maxSeconds);
    status = s != nullptr ? juce::String() : "Couldn't read " + file.getFileName() + ".";
    if (s == nullptr) return false;
    setSample (s);
    return true;
}

void TingleProcessor::getStateInformation (juce::MemoryBlock& out)
{
    auto tree = params.copyState();
    if (auto s = getSample())
    {
        tree.setProperty ("sample", juce::var (s->toFlac()), nullptr);   // recordings travel with the project
        tree.setProperty ("credit", s->credit, nullptr);
    }
    juce::MemoryOutputStream stream (out, false);
    tree.writeToStream (stream);
}

void TingleProcessor::setStateInformation (const void* data, int size)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) size);
    if (! tree.isValid() || ! tree.hasType (params.state.getType())) return;
    SampleData::Ptr s;
    if (const auto* flac = tree["sample"].getBinaryData())
        s = SampleData::fromFlac (*flac, tree["credit"].toString(), Recorder::maxSeconds + 1.0);
    tree.removeProperty ("sample", nullptr);
    tree.removeProperty ("credit", nullptr);
    params.replaceState (tree);
    setSample (s);
}

juce::AudioProcessorEditor* TingleProcessor::createEditor() { return new TingleEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new TingleProcessor(); }
