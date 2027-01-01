#include "Sp404.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace sp404 {
namespace {
// Addresses in the v1.04 image.
constexpr uint32_t kTable = 0x72e3c4, kObject = 0x749618, kChip = 0x7495f4, kMessage = 0x7e0000, kStack = 0x7f0000,
    kLock = 0x6eb7dc, kUnlock = 0x6eb7e4, kSleep = 0x6eea20, kLater = 0x6ef6b2, kLaterStop = 0x6ef768, kParams = 0x74acc4, kFirstParam = 0x72d89c, kButtons = 0x711c64,
    kLineStart = 0x6fa4b6, kLineStop = 0x6fa606, kLineRestart = 0x6fa62c, kLineLength = 0x6fa726, kLineRate = 0x6fa77c, kLineOffset = 0x6fa7e4,
    kSetTempo = 0x6efdb0, kSetTempoNow = 0x6efe3e;
}
const EffectInfo kEffects[kEffectCount] = {
    {"Filter+Drive", {"Cutoff", "Resonance", "Drive"}}, {"Pitch", {"Pitch", "Feedback", "Balance"}}, {"Delay", {"Time", "Feedback", "Balance"}},
    {"Isolator", {"Low", "Mid", "High"}}, {"Vinyl Sim", {"Compressor", "Noise", "Wow/Flutter"}}, {"Reverb", {"Time", "Tone", "Balance"}},
    {"Tape Echo", {"Rate", "Intensity", "Balance"}}, {"Chorus", {"Depth", "Rate", "Balance"}}, {"Flanger", {"Depth", "Rate", "Resonance/Balance"}},
    {"Phaser", {"Depth", "Rate", "Resonance/Balance"}}, {"Tremolo/Pan", {"Depth", "Rate", "Waveform"}}, {"Distortion", {"Drive", "Tone", "Level"}},
    {"Overdrive", {"Drive", "Tone", "Level"}}, {"Fuzz", {"Drive", "Tone", "Level"}}, {"Wah", {"Sens", "Frequency", "Resonance"}},
    {"Octave", {"-2 Oct", "-1 Oct", "Direct"}}, {"Compressor", {"Sustain", "Attack", "Level"}}, {"Equalizer", {"Low", "Mid", "High"}},
    {"Lo-Fi", {"Sample Rate", "Bit", "Filter"}}, {"Noise Gen", {"Color", "Quality", "Level"}}, {"Radio Tuning", {"Tuning", "Noise", "Range"}},
    {"Slicer", {"Pattern", "Rate", "Feedback"}}, {"Ring Mod", {"Frequency", "Sens", "Balance"}}, {"Chromatic PS", {"Pitch 1", "Pitch 2", "Balance"}},
    {"Voice Trans", {"Formant", "Effect", "Direct"}}, {"Center Canceler", {"L-R Balance", "Low", "High"}}, {"Subsonic", {"Pitch", "Threshold", "Balance"}},
    {"BPM Looper", {"Length", "Timing", "Loop off/on"}}, {"DJFX Looper", {"Length", "Speed", "Loop off/on"}}};
bool Firmware::looksLike(const uint8_t* d, size_t n) { return n == 0x200000 && !std::memcmp(d, "DECORRaA", 8); }
bool Firmware::load(const uint8_t* d, size_t n, std::string& e) {
    if (!looksLike(d, n)) { e = "not an SP-404 update file"; return false; }
    uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 1099511628211ull;      // FNV-1a of the whole file
    if (h != 0xbba1bf90016f73bdull) { e = "only the SP-404 v1.04 update is supported"; return false; }
    image.assign(d, d + kUsed); return true;
}
Engine::Engine(const Firmware& f) : fw(f), cpu(f.image, Firmware::kBase, 0x600000, 0x200000, kStack, Firmware::kBase, Firmware::kBase + 0x58000) {
    cpu.ioRead = [this](uint32_t a, unsigned) -> uint32_t {
        if (a == 0xfc00000) return ioData;
        if (a < 0xfc00008 || a > 0xfc00018) return 0;                               // status: always ready
        if (loading) { int32_t l, r; dsp.process(0, 0, l, r); } else { wait = 1; cpu.suspend(); }      // polled in a loop: let the DSP move on
        return dsp.report(); };
    cpu.ioWrite = [this](uint32_t a, uint32_t v, unsigned bytes) {
        if (a == 0xfc00000 && bytes == 4) ioData = v; else if (a == 0xfc00004) { if ((v & 0x1e00) == 0x400) ioData = dsp.word(v & 0x1ff); else dsp.host(v, ioData); } };
    auto& h = cpu.hooks; using C = sp303::V850;
    h[kLock] = h[kUnlock] = [](C&) {}; h[kButtons] = [](C& c) { c.r[10] = 0; };
    // The firmware fades a path out, sleeps, changes it and fades back in. Sleeping suspends the CPU while audio runs on.
    h[kSleep] = [this](C& c) { if (!loading) { wait = std::max(1, int(double(c.r[6] & 0xffff) * 44.1)); c.suspend(); } };
    // Effects open their output in timed steps: each request waits its turn, then comes back as message 12. The timer itself is in ROM.
    h[kLater] = [this](C& c) { if (later.size() < 64) later.push_back({std::max(1, int(double(c.r[7]) * 44.1 / 1000)), int(c.r[8])}); };
    h[kLaterStop] = [this](C&) { later.clear(); };
    h[kLineStop] = [this](C&) { dsp.clearLine(); lineReady = 0; };
    h[kLineStart] = h[kLineRestart] = [this](C&) { dsp.clearLine(); lineReady = 100; };                          // the transfer hardware answers with message 15
    h[kLineRate] = [this](C& c) { lineRate = c.r[7]; }; h[kLineOffset] = [](C&) {};                            // the offset only hides transfer latency
    h[kLineLength] = [this](C& c) { dsp.setLine(unsigned(std::lround(double(c.r[7]) * lineRate / 10000.0)), lineRate == 44100 ? 1 : 2); };
}
// Every effect starts from a freshly booted machine, so a set always reloads the same way.
void Engine::boot() {
    cpu.reset(); cpu.copyIn(Firmware::kBase, fw.image);
    for (uint32_t a = Firmware::kBase + 0x70000; a < Firmware::kBase + Firmware::kUsed; a += 4) if (cpu.rd32(a) == 0xa5a5a5a5) cpu.wr32(a, 0);   // memory the boot code clears
    cpu.wr32(kChip, 0xfc00000);
}
bool Engine::check(bool ok) { if (!ok) { error = "SP-404 code stopped at " + std::to_string(cpu.lastPc()); current = -1; } return ok; }
bool Engine::call(uint32_t f, std::initializer_list<uint32_t> args) { uint32_t i = 6; for (uint32_t a : args) cpu.r[i++] = a; return check(cpu.call(f, *args.begin())); }
bool Engine::event(uint32_t type, int a, int b) {
    cpu.wr32(kMessage, type); cpu.wr32(kMessage + 4, 0); cpu.wr16(kMessage + 8, uint16_t(a)); cpu.wr16(kMessage + 10, uint16_t(b));
    return call(cpu.rd32(kObject + 0x24c), {kMessage});
}
void Engine::writeKnob(int k) { cpu.wr16(kParams + 2 * (cpu.rd32(kFirstParam + 8 * uint32_t(current)) + uint32_t(k)), uint16_t(knobs[k])); }
void Engine::writeTempo() { const uint32_t t = uint32_t(std::lround(tempo * 10)); call(kSetTempo, {kObject, t}); call(kSetTempoNow, {kObject, t}); cpu.wr32(kObject + 0x458, t); cpu.wr16(kParams + 4, uint16_t(t)); }
bool Engine::select(int e) {
    if (e < 0 || e >= kEffectCount) { error = "no such effect"; return false; }
    error.clear(); loading = true; wait = lineReady = 0; current = e; dsp.clear(); boot();
    const uint32_t t = kTable + 16 * uint32_t(e), first = cpu.rd32(t + 4), last = cpu.rd32(t + 8), p = cpu.rd32(t + 12);
    for (uint32_t a = 0; a < Mr3::kWords; ++a) dsp.setWord(a, a >= first && a <= last ? cpu.rd32(p + 4 * (a - first)) : 0);
    cpu.wr32(kObject + 0x240, uint32_t(e)); cpu.wr32(kObject + 0x244, 1); cpu.wr32(kObject + 0x248, 0xffffffff); cpu.wr32(kObject + 0x24c, cpu.rd32(t));
    cpu.wr16(kParams + 2 * 0x15, uint16_t(e)); for (int k = 0; k < 3; ++k) writeKnob(k);
    later.clear(); writeTempo();
    bool ok = current == e; for (uint32_t m : {0u, 1u, 11u, 14u}) ok = ok && event(m, e);                     // construct, start, loaded, open
    loading = false; std::fill(changed, changed + 3, false); tempoChanged = false; return ok;
}
void Engine::setKnob(int k, int v) { if (k < 0 || k > 2) return; v = std::clamp(v, 0, 127); if (v != knobs[k]) { knobs[k] = v; changed[k] = true; } }
void Engine::setTempo(double b) { b = std::clamp(std::isfinite(b) && b > 0 ? b : 120.0, 40.0, 250.0); if (std::fabs(b - tempo) >= 0.05) { tempo = b; tempoChanged = true; } }
void Engine::pump() {
    if (current < 0) return;
    if (cpu.suspended()) { if (--wait > 0) return; if (!check(cpu.resume()) || cpu.suspended()) return; }
    if (!later.empty() && --later.front().samples <= 0) { const int id = later.front().id; later.erase(later.begin()); event(12, id); return; }
    if (lineReady && !--lineReady) { event(15); return; }
    for (int k = 0; k < 3; ++k) if (changed[k]) { changed[k] = false; writeKnob(k); event(4, k, knobs[k]); return; }
    if (tempoChanged) { tempoChanged = false; writeTempo(); if (current >= 0) event(8); }
}
void Engine::process(const float* il, const float* ir, float* ol, float* orr, int n) {
    auto q = [](float x) { return int32_t(std::lrintf(std::clamp(std::isfinite(x) ? x : 0.f, -1.f, 1.f) * 8388607.f)); };
    for (int i = 0; i < n; ++i) { pump(); int32_t l, r; dsp.process(q(il[i]), q(ir[i]), l, r); ol[i] = float(l) / 8388608.f; orr[i] = float(r) / 8388608.f; }
}
}
