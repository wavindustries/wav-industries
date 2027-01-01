#include "Plugin.h"
#include "Editor.h"
using namespace juce;
static constexpr size_t kFifo = 1 << 16;
static AudioProcessorValueTreeState::ParameterLayout layout() {
    AudioProcessorValueTreeState::ParameterLayout p; StringArray names;
    for (auto& e : sp303::kEffects) names.add(e.name);
    p.add(std::make_unique<AudioParameterChoice>(ParameterID{"effect", 1}, "Effect", names, 0));
    for (int i = 0; i < 3; ++i) p.add(std::make_unique<AudioParameterInt>(ParameterID{"ctrl" + String(i + 1), 1}, "Ctrl " + String(i + 1), 0, 127, 64));
    p.add(std::make_unique<AudioParameterFloat>(ParameterID{"in", 1}, "Input", NormalisableRange<float>(-24.f, 24.f, 0.1f), 0.f, AudioParameterFloatAttributes().withLabel("dB")));
    p.add(std::make_unique<AudioParameterFloat>(ParameterID{"out", 1}, "Output", NormalisableRange<float>(-24.f, 24.f, 0.1f), 0.f, AudioParameterFloatAttributes().withLabel("dB")));
    p.add(std::make_unique<AudioParameterBool>(ParameterID{"bypass", 1}, "Bypass", false));
    return p;
}
PropertiesFile::Options FxProcessor::options() { PropertiesFile::Options o; o.applicationName = "MR2FX"; 
   #if JUCE_LINUX
    o.folderName = ".config/MR2FX";
   #else
    o.folderName = "MR2FX";
   #endif
    o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support"; return o; }
FxProcessor::FxProcessor() : AudioProcessor(BusesProperties().withInput("Input", AudioChannelSet::stereo()).withOutput("Output", AudioChannelSet::stereo())), state(*this, nullptr, "state", layout()) {
    effect = state.getRawParameterValue("effect"); for (int i = 0; i < 3; ++i) knob[i] = state.getRawParameterValue("ctrl" + String(i + 1));
    inGain = state.getRawParameterValue("in"); outGain = state.getRawParameterValue("out"); bypass = state.getParameter("bypass");
    fifoL.assign(kFifo, 0.f); fifoR = dryL = dryR = fifoL;
    PropertiesFile pf(options()); const String path = pf.getValue("firmware"); if (path.isNotEmpty() && File(path).exists()) loadFirmware(File(path), false);
}
String FxProcessor::loadFirmware(const File& source, bool remember) {
    auto r = std::make_unique<Rig>(); std::string err = "no _0000N.mid files found there"; 
    auto feed = [&](const MemoryBlock& m) { return r->fw.addMidiFile(static_cast<const uint8_t*>(m.getData()), m.getSize(), err); };
    auto wanted = [](const String& n) { return n.matchesWildcard("*0000?.mid", true); };
    if (source.hasFileExtension("zip")) {
        ZipFile z(source);
        for (int i = 0; i < z.getNumEntries(); ++i) if (const auto* e = z.getEntry(i); wanted(e->filename.fromLastOccurrenceOf("/", false, false)) && e->uncompressedSize < 1000000)
            if (std::unique_ptr<InputStream> s{z.createStreamForEntry(i)}) { MemoryBlock m; s->readIntoMemoryBlock(m, 1000000); if (!feed(m)) return err; }
    } else {
        const File dir = source.isDirectory() ? source : source.getParentDirectory();
        for (auto& f : dir.findChildFiles(File::findFiles, false, "*.mid")) if (wanted(f.getFileName()) && f.getSize() < 1000000) { MemoryBlock m; f.loadFileAsData(m); if (!feed(m)) return err; }
    }
    if (!r->fw.valid()) return err.empty() ? "that update is incomplete (need all eight files)" : String(err);
    r->engine = std::make_unique<sp303::Engine>(r->fw);
    if (!r->engine->select(0)) return r->engine->lastError();
    { const SpinLock::ScopedLockType g(lock); std::swap(rig, r); activeEffect = -1; }
    ready = true;
    if (remember) { PropertiesFile pf(options()); pf.setValue("firmware", source.getFullPathName()); pf.saveIfNeeded(); }
    return {};
}
void FxProcessor::resetStreams() {
    std::fill(fifoL.begin(), fifoL.end(), 0.f); std::fill(fifoR.begin(), fifoR.end(), 0.f); std::fill(dryL.begin(), dryL.end(), 0.f); std::fill(dryR.begin(), dryR.end(), 0.f);
    rd = 0; dryPos = 0; down.prepare(rate, 44100.0); up.prepare(44100.0, rate);
    // Frames queued ahead so the output FIFO can never run dry, plus both filters' delay.
    const int queue = resample ? int(std::ceil(rate / 44100.0)) + 2 : 0; wr = size_t(queue);
    latency = resample ? queue + int(std::lround(sp303::Resampler::kHalf * (1.0 + rate / 44100.0))) : 0;
}
void FxProcessor::prepareToPlay(double sr, int) {
    rate = sr; resample = std::fabs(sr - 44100.0) > 0.5; resetStreams(); setLatencySamples(latency);
    const SpinLock::ScopedLockType g(lock); activeEffect = -1; mix = bypass->getValue() > 0.5f ? 0.f : 1.f;
}
void FxProcessor::runEngine(float& l, float& r) { float a, b; rig->engine->process(&l, &r, &a, &b, 1); l = a; r = b; }
void FxProcessor::processBlock(AudioBuffer<float>& buf, MidiBuffer&) {
    ScopedNoDenormals nd; const int n = buf.getNumSamples(); if (buf.getNumChannels() < 2 || n == 0) return;
    if (getMainBusNumInputChannels() == 1) buf.copyFrom(1, 0, buf, 0, 0, n);
    const SpinLock::ScopedTryLockType g(lock); const bool run = g.isLocked() && rig != nullptr;
    if (run) {
        auto& e = *rig->engine;
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) if (auto bpm = p->getBpm()) e.setTempo(*bpm);
        for (int i = 0; i < 3; ++i) e.setKnob(i, int(knob[i]->load() + 0.5f));
        if (const int fx = int(effect->load() + 0.5f); fx != activeEffect) { e.select(fx); activeEffect = fx; }
    }
    const float gi = Decibels::decibelsToGain(inGain->load()), go = Decibels::decibelsToGain(outGain->load()); const float target = run && bypass->getValue() < 0.5f ? 1.f : 0.f;
    float *L = buf.getWritePointer(0), *R = buf.getWritePointer(1);
    for (int i = 0; i < n; ++i) {
        gIn += 0.002f * (gi - gIn); gOut += 0.002f * (go - gOut); mix += 0.005f * (target - mix);
        const float dl = L[i], dr = R[i]; float wl = dl * gIn, wrr = dr * gIn;
        dryL[dryPos % kFifo] = dl; dryR[dryPos % kFifo] = dr;
        const size_t dp = (dryPos - size_t(latency)) % kFifo; ++dryPos;
        if (!resample) { if (run) runEngine(wl, wrr); }
        else {
            down.push(wl, wrr, [&](float a, float b) { if (run) runEngine(a, b);
                up.push(a, b, [&](float c, float d) { fifoL[wr % kFifo] = c; fifoR[wr % kFifo] = d; ++wr; }); });
            if (rd < wr) { wl = fifoL[rd % kFifo]; wrr = fifoR[rd % kFifo]; ++rd; } else wl = wrr = 0;
        }
        L[i] = dryL[dp] + mix * (wl * gOut - dryL[dp]); R[i] = dryR[dp] + mix * (wrr * gOut - dryR[dp]);
    }
}
AudioProcessorEditor* FxProcessor::createEditor() { return new FxEditor(*this); }
void FxProcessor::getStateInformation(MemoryBlock& m) { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, m); }
void FxProcessor::setStateInformation(const void* d, int n) { if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(state.state.getType())) state.replaceState(ValueTree::fromXml(*x)); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FxProcessor(); }
