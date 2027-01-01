#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include "Engine.h"

namespace {
const char* kNoteNames[10] = { "C", "D", "E", "F", "G", "A", "B", "C'", "D'", "E'" };
const double kDivisions[] = { 1.0, 0.5, 0.25, 0.125, 0.0625 };
juce::String stepId(int i) { return "step" + juce::String(i + 1); }

juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto choice = [&](const String& id, const String& name, StringArray items, int def) {
        l.add(std::make_unique<AudioParameterChoice>(ParameterID{ id, 1 }, name, items, def)); };
    auto flt = [&](const String& id, const String& name, NormalisableRange<float> r, float def) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{ id, 1 }, name, r, def)); };
    choice("mode", "Mode", { "Off", "Keys", "Keys + Sequencer" }, 1);
    choice("range", "Range", { "1-4", "1-6", "1-8", "1-10" }, 3);
    choice("volume", "Volume", { "Lo", "Med", "Hi" }, 1);
    flt("speed", "Speed", { 0.f, 1.f }, 0.5f);
    flt("pitch", "Pitch", { -5.f, 10.f, 0.01f }, 0.f);
    l.add(std::make_unique<AudioParameterBool>(ParameterID{ "sync", 1 }, "Host Sync", false));
    choice("division", "Sync Step", { "1/4", "1/8", "1/16", "1/32", "1/64" }, 2);
    flt("width", "Pulse Width", { 0.03f, 0.5f }, 0.08f);
    flt("speaker", "Speaker", { 0.f, 1.f, 0.05f }, 0.7f);
    l.add(std::make_unique<AudioParameterBool>(ParameterID{ "chromatic", 1 }, "Chromatic MIDI", false));
    StringArray notes{ "Empty" }; for (auto* n : kNoteNames) notes.add(n);
    const int demo[10] = { 1, 3, 5, 0, 8, 7, 0, 5, 3, 2 };
    for (int i = 0; i < 10; ++i) choice(stepId(i), "Step " + String(i + 1), notes, demo[i]);
    return l;
}
// Speed slider: 0 = slow (0.68 s per step), 1 = fast (0.03 s per step).
double stepSeconds(float speed) { return 0.68 * std::pow(0.03 / 0.68, (double) speed); }
}

class NosumProcessor : public juce::AudioProcessor {
public:
    NosumProcessor() : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)),
                     state(*this, nullptr, "NOSUM", layout()) {}
    const juce::String getName() const override { return "NOSUM"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto o = l.getMainOutputChannelSet();
        return o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo(); }
    void prepareToPlay(double sr, int) override { engine.prepare(sr); keyboard.reset(); }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        buf.clear();
        const int total = buf.getNumSamples();
        keyboard.processNextMidiBuffer(midi, 0, total, true);
        auto v = [this](const juce::String& id) { return state.getRawParameterValue(id)->load(); };
        nosum::Params p;
        p.mode = (int) v("mode"); p.range = 4 + 2 * (int) v("range"); p.volume = (int) v("volume");
        p.stepSeconds = stepSeconds(v("speed")); p.pitchSemis = v("pitch"); p.pulseWidth = v("width");
        p.speaker = v("speaker"); p.sync = v("sync") > 0.5f; p.stepQuarters = kDivisions[(int) v("division")];
        for (int i = 0; i < 10; ++i) p.steps[i] = (int) v(stepId(i)) - 1;
        const bool chromatic = v("chromatic") > 0.5f;
        if (auto* head = getPlayHead()) if (auto pos = head->getPosition()) {
            p.hostPlaying = pos->getIsPlaying();
            p.ppq = pos->getPpqPosition().orFallback(0.0);
            p.bpm = pos->getBpm().orFallback(120.0);
        }
        const double ppq0 = p.ppq;
        float* out = buf.getWritePointer(0);
        int done = 0;
        auto render = [&](int to) {
            if (to <= done) return;
            p.ppq = ppq0 + done * p.bpm / 60.0 / getSampleRate();
            engine.process(out + done, to - done, p); done = to; };
        for (const auto meta : midi) {
            render(juce::jlimit(0, total, meta.samplePosition));
            const auto m = meta.getMessage();
            // MIDI middle C plays the toy's lowest key.
            const int semis = m.getNoteNumber() - 60;
            const int pc = ((semis % 12) + 12) % 12;
            const bool white = pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
            if (m.isNoteOn() && (chromatic || (white && semis >= 0 && semis <= 16))) engine.noteOn(m.getNoteNumber(), semis);
            else if (m.isNoteOff()) engine.noteOff(m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
        }
        render(total);
        for (int ch = 1; ch < buf.getNumChannels(); ++ch) buf.copyFrom(ch, 0, buf, 0, 0, total);
        playing.store(engine.playingStep());
        stepTime.store((float) (p.sync ? p.stepQuarters * 60.0 / p.bpm : p.stepSeconds));
    }
    void getStateInformation(juce::MemoryBlock& d) override {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, d); }
    void setStateInformation(const void* d, int n) override {
        if (auto xml = getXmlFromBinary(d, n)) if (xml->hasTagName(state.state.getType()))
            state.replaceState(juce::ValueTree::fromXml(*xml)); }

    juce::AudioProcessorValueTreeState state;
    juce::MidiKeyboardState keyboard;
    std::atomic<int> playing{ -1 };
    std::atomic<float> stepTime{ 0.15f };
private:
    nosum::Engine engine;
};

#include "Editor.h"

juce::AudioProcessorEditor* NosumProcessor::createEditor() { return new NosumEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NosumProcessor(); }
