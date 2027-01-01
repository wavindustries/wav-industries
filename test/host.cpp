// Drives the real processor: pitch, rest handling, host sync and state recall.
#include "../Source/Plugin.cpp"
#include <cstdio>
struct Head : juce::AudioPlayHead { double ppq = 0; bool play = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setIsPlaying(play); i.setBpm(120.0); i.setPpqPosition(ppq); return i; } };
static int fails = 0;
static void check(bool ok, const char* what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++fails; }
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    NosumProcessor p; Head head; p.setPlayHead(&head); p.setRateAndBufferSizeDetails(48000, 480); p.prepareToPlay(48000, 480);
    auto set = [&](const char* id, float v) { auto* q = p.state.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); };
    set("speaker", 0); 
    auto block = [&](juce::MidiBuffer m = {}) { juce::AudioBuffer<float> b(2, 480); p.processBlock(b, m); head.ppq += 0.02; return b; };
    auto hz = [&] { int n = 0; float last = 0; for (int i = 0; i < 100; ++i) { auto b = block(); auto* d = b.getReadPointer(0);
        for (int k = 0; k < 480; ++k) { if (d[k] > 0.1f && last <= 0.1f) ++n; last = d[k]; } } return n / 1.0; };
    juce::MidiBuffer on; on.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0); block(on);
    const double f = hz(); printf("middle C -> %.0f Hz\n", f); check(std::abs(f - 525) < 4, "lowest key pitch");
    juce::MidiBuffer off; off.addEvent(juce::MidiMessage::noteOff(1, 60), 0); block(off); block();
    check(block().getMagnitude(0, 480) < 0.01f, "silent after release");
    juce::MidiBuffer black; black.addEvent(juce::MidiMessage::noteOn(1, 61, 0.8f), 0); block(black);
    check(block().getMagnitude(0, 480) < 0.01f, "black key ignored by default");
    set("mode", 2); set("sync", 1); set("division", 0);   // one step per quarter note
    for (int i = 0; i < 10; ++i) set(("step" + juce::String(i + 1)).toRawUTF8(), i == 1 ? 0.f : 1.f);
    head.ppq = 0.5; block(); check(block().getMagnitude(0, 480) > 0.05f && p.playing == 0, "synced step 1 sounds");
    head.ppq = 1.5; block(); check(block().getMagnitude(0, 480) < 0.01f && p.playing == 1, "empty step is a timed rest");
    head.ppq = 10.5; block(); check(p.playing == 0, "range 1-10 wraps");
    head.play = false; block(); block(); check(block().getMagnitude(0, 480) < 0.01f, "synced sequencer stops with transport");
    juce::MemoryBlock m; p.getStateInformation(m); set("step3", 7); p.setStateInformation(m.getData(), (int) m.getSize());
    check((int) p.state.getRawParameterValue("step3")->load() == 1, "state recall");
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor()); set("mode", 2); set("sync", 0); head.play = true; set("speed", 0.3f); set("speaker", 0.7f);
    const int demo[10] = { 1, 3, 5, 0, 8, 7, 0, 5, 3, 2 }; for (int i = 0; i < 10; ++i) set(("step" + juce::String(i + 1)).toRawUTF8(), (float) demo[i]);
    ed->setSize(960, 947);
    for (int i = 0; i < 150; ++i) { block(); juce::MessageManager::getInstance()->runDispatchLoopUntil(10); }
    auto img = ed->createComponentSnapshot(ed->getLocalBounds());
    juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile("panel.png"); out.deleteFile();
    juce::FileOutputStream os(out); juce::PNGImageFormat().writeImageToStream(img, os);
    return fails;
}
