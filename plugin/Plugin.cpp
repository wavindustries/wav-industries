#include "Plugin.h"
#include "Editor.h"
using namespace juce;
static constexpr size_t kFifo = 1 << 16;
AudioProcessorValueTreeState::ParameterLayout FxProcessor::layout() {
    AudioProcessorValueTreeState::ParameterLayout p; StringArray names;
    for (auto& e : sp303::kEffects) names.add(e.name);
    p.add(std::make_unique<AudioParameterChoice>(ParameterID{"effect", 1}, "Effect", names, 0));
    for (int i = 0; i < 3; ++i) p.add(std::make_unique<AudioParameterInt>(ParameterID{"ctrl" + String(i + 1), 1}, "Ctrl " + String(i + 1), 0, 127, 64));
    p.add(std::make_unique<AudioParameterFloat>(ParameterID{"in", 1}, "Input", NormalisableRange<float>(-24.f, 24.f, 0.1f), 0.f, AudioParameterFloatAttributes().withLabel("dB")));
    p.add(std::make_unique<AudioParameterFloat>(ParameterID{"out", 1}, "Output", NormalisableRange<float>(-24.f, 24.f, 0.1f), 0.f, AudioParameterFloatAttributes().withLabel("dB")));
    p.add(std::make_unique<AudioParameterBool>(ParameterID{"bypass", 1}, "Bypass", false));
    // Added in 0.2. Everything above keeps its id, range and order so sets saved with 0.1 load unchanged.
    p.add(std::make_unique<AudioParameterChoice>(ParameterID{"machine", 2}, "Machine", StringArray{"303", "808"}, 0));
    p.add(std::make_unique<AudioParameterInt>(ParameterID{"patch808", 2}, "808 Patch", 0, kPatches - 1, 0, AudioParameterIntAttributes()
        .withStringFromValueFunction([this](int v, int) { const auto l = patches(); return l && v < int(l->size()) ? String((*l)[size_t(v)].name) : String(v + 1); })
        .withValueFromStringFunction([this](const String& t) { if (const auto l = patches()) for (size_t i = 0; i < l->size(); ++i) if (t == String((*l)[i].name)) return int(i); return t.getIntValue() - 1; })));
    for (int i = 0; i < 6; ++i) {
        auto slot = [this, i]() -> std::pair<Patches, const sp808::Macro*> { auto l = patches(); const int v = patch ? currentPatch() : 0; const auto* m = l && v < int(l->size()) ? &(*l)[size_t(v)].macros[size_t(i)] : nullptr; return {l, m}; };
        p.add(std::make_unique<AudioParameterFloat>(ParameterID{"macro" + String(i + 1), 2}, "808 Knob " + String(i + 1), NormalisableRange<float>(0.f, 1.f), 0.5f, AudioParameterFloatAttributes()
            .withStringFromValueFunction([slot](float x, int) { const auto s = slot(); return s.second && s.second->param >= 0 ? String(s.second->text(x)) : String(x, 2); })
            .withValueFromStringFunction([slot](const String& t) { const auto s = slot(); float x; return s.second && s.second->parse(t.trim().toStdString(), x) ? x : t.getFloatValue(); })));
    }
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
    machine = state.getRawParameterValue("machine"); for (int i = 0; i < 6; ++i) macro[i] = state.getRawParameterValue("macro" + String(i + 1)); patch = state.getRawParameterValue("patch808"); state.addParameterListener("patch808", this);
    fifoL.assign(kFifo, 0.f); fifoR = dryL = dryR = fifoL;
    PropertiesFile pf(options()); for (const char* key : {"firmware", "firmware808"}) if (const String path = pf.getValue(key); path.isNotEmpty() && File(path).exists()) loadFirmware(File(path), false);
}
FxProcessor::~FxProcessor() { cancelPendingUpdate(); state.removeParameterListener("patch808", this); }
// Choosing another 808 patch puts the six knobs where that patch has them - except while a saved set is being restored.
// Hosts like to repeat a value they already sent, which must not disturb knobs the user has since moved.
void FxProcessor::parameterChanged(const String&, float v) { if (!restoring && !(macrosSet && int(v + 0.5f) == knobPatch)) { macrosSet = false; triggerAsyncUpdate(); } }
void FxProcessor::handleAsyncUpdate() {
    const auto l = patches(); const int v = currentPatch(); if (macrosSet || !l || v >= int(l->size())) return;
    for (int i = 0; i < 6; ++i) { auto* p = state.getParameter("macro" + String(i + 1)); p->beginChangeGesture(); p->setValueNotifyingHost((*l)[size_t(v)].macros[size_t(i)].position()); p->endChangeGesture(); }
    knobPatch = v; macrosSet = true;
}
String FxProcessor::loadFirmware(const File& source, bool remember, int* loaded) {
    std::vector<MemoryBlock> files[2];
    auto take = [&](const String& name, MemoryBlock&& m) {
        const auto* d = static_cast<const uint8_t*>(m.getData());
        if (sp808::Firmware::looksLike(d, m.getSize())) files[m808].push_back(std::move(m)); else if (name.matchesWildcard("*0000?.mid", true)) files[m303].push_back(std::move(m)); };
    if (source.hasFileExtension("zip")) {
        ZipFile z(source);
        for (int i = 0; i < z.getNumEntries(); ++i) if (const auto* e = z.getEntry(i); e->filename.endsWithIgnoreCase(".mid") && e->uncompressedSize < 1000000)
            if (std::unique_ptr<InputStream> s{z.createStreamForEntry(i)}) { MemoryBlock m; s->readIntoMemoryBlock(m, 1000000); take(e->filename.fromLastOccurrenceOf("/", false, false), std::move(m)); }
    } else {
        const File dir = source.isDirectory() ? source : source.getParentDirectory();
        for (auto& f : dir.findChildFiles(File::findFiles, false, "*.mid")) if (f.getSize() < 1000000) { MemoryBlock m; if (f.loadFileAsData(m)) take(f.getFileName(), std::move(m)); }
        // A folder holding both updates: go by the file that was picked.
        if (source.existsAsFile() && !files[m303].empty() && !files[m808].empty()) { MemoryBlock m; source.loadFileAsData(m); files[sp808::Firmware::looksLike(static_cast<const uint8_t*>(m.getData()), m.getSize()) ? m303 : m808].clear(); }
    }
    const int m = files[m808].empty() ? m303 : m808; if (loaded) *loaded = m;
    std::string err = files[m].empty() ? "no SP-303 v1.02 or SP-808 v1.050 update files found there" : "";
    auto feed = [&](auto& fw) { for (auto& f : files[m]) if (!fw.addMidiFile(static_cast<const uint8_t*>(f.getData()), f.getSize(), err)) return false; return fw.valid(); };
    auto failed = [&] { return err.empty() ? String("that update is incomplete (need all eight files)") : String(err); };
    if (m == m303) {
        auto r = std::make_unique<Rig>(); if (!feed(r->fw)) return failed();
        r->engine = std::make_unique<sp303::Engine>(r->fw); if (!r->engine->select(0)) return r->engine->lastError();
        const SpinLock::ScopedLockType g(lock); std::swap(rig, r); activeEffect = -1;
    } else {
        auto r = std::make_unique<Rig808>(); if (!feed(r->fw)) return failed();
        r->engine = std::make_unique<sp808::Engine>(r->fw); if (int(r->engine->presets().size()) != kPatches || !r->engine->select(0)) return "the SP-808 update could not be started: " + String(r->engine->lastError());
        { const SpinLock::ScopedLockType g(listLock); list = std::make_shared<const std::vector<sp808::Preset>>(r->engine->presets()); }
        { const SpinLock::ScopedLockType g(lock); std::swap(rig808, r); activePatch = -1; forceMacros = macrosSet.load(); }
        if (!macrosSet) triggerAsyncUpdate();
    }
    ready[m] = true;
    if (remember) { PropertiesFile pf(options()); pf.setValue(m == m808 ? "firmware808" : "firmware", source.getFullPathName()); pf.saveIfNeeded(); }
    return {};
}
// Audio thread. After a patch change the engine already has the patch's own settings, so a knob only counts once it moves.
void FxProcessor::update808() {
    auto& e = *rig808->engine; const int p = currentPatch(); const bool all = forceMacros.exchange(false);
    if (p != activePatch) { e.select(p); activePatch = p; for (int i = 0; i < 6; ++i) macroSeen[i] = macro[i]->load(); }
    for (int i = 0; i < 6; ++i) if (const float x = macro[i]->load(); all || x != macroSeen[i]) { macroSeen[i] = x; e.setMacro(i, x); }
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
    const SpinLock::ScopedLockType g(lock); activeEffect = activePatch = -1; forceMacros = macrosSet.load(); mix = bypass->getValue() > 0.5f ? 0.f : 1.f;
}
void FxProcessor::runEngine(float& l, float& r) { float a, b; if (activeMachine == m808) rig808->engine->process(&l, &r, &a, &b, 1); else rig->engine->process(&l, &r, &a, &b, 1); l = a; r = b; }
void FxProcessor::processBlock(AudioBuffer<float>& buf, MidiBuffer&) {
    ScopedNoDenormals nd; const int n = buf.getNumSamples(); if (buf.getNumChannels() < 2 || n == 0) return;
    if (getMainBusNumInputChannels() == 1) buf.copyFrom(1, 0, buf, 0, 0, n);
    const SpinLock::ScopedTryLockType g(lock); const int m = currentMachine(); const bool run = g.isLocked() && (m == m808 ? rig808 != nullptr : rig != nullptr);
    if (run) {
        double bpm = 0; if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) if (auto b = p->getBpm()) bpm = *b;
        if (m != activeMachine) { activeMachine = m; activeEffect = activePatch = -1; if (macrosSet) forceMacros = true; mix = 0; }      // fade the newly chosen machine in
        if (m == m808) { if (bpm > 0) rig808->engine->setTempo(bpm); update808(); }
        else {
            auto& e = *rig->engine; if (bpm > 0) e.setTempo(bpm);
            for (int i = 0; i < 3; ++i) e.setKnob(i, int(knob[i]->load() + 0.5f));
            if (const int fx = int(effect->load() + 0.5f); fx != activeEffect) { e.select(fx); activeEffect = fx; }
        }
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
void FxProcessor::getStateInformation(MemoryBlock& m) { if (auto x = state.copyState().createXml()) { x->setAttribute("knobs808", macrosSet ? 1 : 0); copyXmlToBinary(*x, m); } }
void FxProcessor::setStateInformation(const void* d, int n) {
    auto x = getXmlFromBinary(d, n); if (!x || !x->hasTagName(state.state.getType())) return;
    const bool set = x->getBoolAttribute("knobs808"); x->removeAttribute("knobs808");
    // Sets from 0.1 know nothing of the parameters added since: put those back to their defaults, which means the 303.
    for (const char* id : {"machine", "patch808", "macro1", "macro2", "macro3", "macro4", "macro5", "macro6"}) if (!x->getChildByAttribute("id", id)) {
        auto* c = x->createNewChildElement("PARAM"); c->setAttribute("id", id); auto* p = state.getParameter(id); c->setAttribute("value", double(p->convertFrom0to1(p->getDefaultValue()))); }
    restoring = true; state.replaceState(ValueTree::fromXml(*x)); restoring = false; knobPatch = currentPatch(); macrosSet = set; if (set) forceMacros = true; else triggerAsyncUpdate();
}
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FxProcessor(); }
