#include "Engine.h"
#include <algorithm>
#include <cmath>
namespace sp303 {
const EffectInfo kEffects[26] = {
    {"Filter+Drive", 0, {"Cutoff", "Resonance", "Drive"}}, {"Pitch", 1, {"Pitch", "Feedback", "Balance"}},
    {"Delay", 3, {"Time", "Feedback", "Balance"}},          {"Vinyl Sim", 4, {"Compressor", "Noise", "Wow/Flutter"}},
    {"Isolator", 5, {"Low", "Mid", "High"}},                {"Reverb", 6, {"Time", "Tone", "Balance"}},
    {"Tape Echo", 14, {"Rate", "Intensity", "Balance"}},    {"Chorus", 13, {"Depth", "Rate", "Balance"}},
    {"Flanger", 7, {"Depth", "Rate", "Resonance/Balance"}}, {"Phaser", 8, {"Depth", "Rate", "Resonance/Balance"}},
    {"Tremolo/Pan", 17, {"Depth", "Rate", "Waveform"}},     {"Distortion", 10, {"Drive", "Tone", "Level"}},
    {"Overdrive", 11, {"Drive", "Tone", "Level"}},          {"Fuzz", 12, {"Drive", "Tone", "Level"}},
    {"Wah", 9, {"Sens", "Frequency", "Resonance"}},         {"Octave", 25, {"-2 Oct", "-1 Oct", "Direct"}},
    {"Compressor", 16, {"Sustain", "Attack", "Level"}},     {"Equalizer", 18, {"Low", "Mid", "High"}},
    {"Lo-Fi", 20, {"Sample Rate", "Bit", "Filter"}},        {"Noise Gen", 15, {"Color", "Quality", "Level"}},
    {"Radio Tuning", 19, {"Tuning", "Noise", "Range"}},     {"Slicer", 22, {"Pattern", "Rate", "Feedback"}},
    {"Ring Mod", 23, {"Frequency", "Sens", "Balance"}},     {"Chromatic PS", 2, {"Pitch 1", "Pitch 2", "Balance"}},
    {"Voice Trans", 24, {"Formant", "Effect", "Direct"}},   {"Center Canceler", 21, {"L-R Balance", "Low", "High"}}};
namespace { constexpr uint32_t kTable = 0x10096c, kEventPtr = 0x4e0000; }
Engine::Engine(const Firmware& f) : cpu(f), fw(f) {
    auto& h = cpu.hooks;
    h[0x118490] = [this](V850& c) { dsp.setCoef8(c.r[6], int(c.r[7])); };
    h[0x11841c] = [this](V850& c) { dsp.setCoef15(c.r[6], int(c.r[7])); };
    h[0x118400] = [this](V850& c) { dsp.setCoef15(c.r[6], int(c.r[7]), c.r[8]); };
    h[0x11844c] = [this](V850& c) { dsp.setWord(c.r[6], (dsp.word(c.r[6]) & 0xfffc00) | (c.r[8] & 3) << 8 | (c.r[7] & 255)); };
    h[0x11834c] = [this](V850& c) { dsp.setCoef8(c.r[6], int(c.r[7])); };                         // de-zippered write: jump to the end value
    h[0x1183c4] = [this](V850& c) { const uint32_t a = c.r[6]; dsp.setCoef8(a, int(c.r[7])); dsp.setCoef8(a + 1, int(c.r[8])); };
    h[0x118398] = [this](V850& c) { const uint32_t a = c.r[6]; const uint32_t s2 = c.rd32(c.r[3] + 16);
        dsp.setWord(a, (dsp.word(a) & 0xfffc00) | (c.r[8] & 3) << 8 | (c.r[7] & 255)); dsp.setWord(a + 1, (dsp.word(a + 1) & 0xfffc00) | (s2 & 3) << 8 | (c.r[9] & 255)); };
    h[0x1184c4] = [this](V850& c) { dsp.setEramField(c.r[6], c.r[7], dsp.word(c.r[6]) >> 21 & 3); };
    h[0x118524] = [this](V850& c) { dsp.setEramField(c.r[6], c.r[7], c.r[8]); };
    h[0x1184f4] = [this](V850& c) { dsp.setEramField(c.r[6], dsp.eramAddress(c.r[6]), c.r[7]); };
    h[0x118540] = [this](V850& c) { dsp.setEramField(c.r[6], 0, 0); };
    h[0x113024] = [this](V850& c) { for (int i = 0; i < 3; ++i) c.wr32(c.r[6] + 4 * i, uint32_t(knobs[i])); };
    h[0x133c4c] = [this](V850& c) { c.r[10] = parameter(c.r[6], c.r[7]); };
    h[0x1125b4] = [](V850&) {};                                                                    // short busy wait
    h[0x113058] = h[0x113678] = [this](V850&) { timers.clear(); };
    h[0x1130a0] = [this](V850& c) { const uint32_t us = std::clamp<uint32_t>(c.r[6], 100, 10000000), id = c.r[7];
        timers.erase(std::remove_if(timers.begin(), timers.end(), [&](const Timer& t) { return t.id == id; }), timers.end());
        timers.push_back({int64_t(us) * 441 / 10000, id, c.r[8]}); };
}
// Delay times are note values of a 4/4 bar, in samples, as the firmware computes them (T32 ... T1).
// Steps longer than the 63945-sample limit fall back to the longest one that fits.
static uint32_t noteSamples(uint32_t bar, int step) {
    switch (step) { case 0: return bar / 32; case 1: return bar / 16; case 2: return bar * 3 / 32; case 3: return bar / 12; case 4: return bar / 8;
        case 5: return bar * 3 / 16; case 6: return bar / 6; case 8: return bar * 3 / 8; case 9: return bar / 3; case 10: return bar / 2;
        case 11: return bar * 3 / 4; case 12: return bar; default: return bar / 4; }
}
int Engine::delayStep() const {
    int s = knobs[0] * 13 / 128;
    while (s > 0 && noteSamples(barSamples(), s) >= 0xf9ca) --s;
    return s;
}
const char* Engine::delayStepName() const {
    static const char* n[13] = {"T32", "T16", "T16.", "T8 3", "T8", "T8.", "T4 3", "T4", "T4.", "T2 3", "T2", "T2.", "T1"};
    return n[delayStep()];
}
uint32_t Engine::parameter(uint32_t id, uint32_t) const {
    if (id >= 0x81 && id <= 0x83) return uint32_t(knobs[id - 0x81]);
    if (id == 0x4d) return std::min<uint32_t>(noteSamples(barSamples(), delayStep()), 0xf9c9);
    if (id == 0x3a) return barSamples();
    if (id == 0x13a) return uint32_t(knobs[1]);          // Slicer rate, re-read on tempo change
    return 0;
}
void Engine::setTempo(double bpm) {
    bpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 40.0, 300.0);
    if (std::fabs(bpm - tempo) < 0.01) return;
    tempo = bpm;
    if (current >= 0 && (kEffects[current].program == 3 || kEffects[current].program == 22)) event(4, 3, 0);
}
bool Engine::event(uint32_t type, uint32_t a, uint32_t b) {
    if (current < 0) return false;
    const uint32_t f = fw.u32(kTable + 20 * kEffects[current].program);
    const uint32_t v[4] = {type, 0, a, b}; for (int i = 0; i < 4; ++i) cpu.wr32(kEventPtr + 4 * i, v[i]);
    if (cpu.call(f, kEventPtr)) return true;
    error = std::string("parameter code failed in ") + kEffects[current].name; return false;
}
bool Engine::select(int e) {
    if (e < 0 || e >= 26 || !fw.valid()) { error = "no firmware"; return false; }
    timers.clear(); cpu.reset(); dsp.clear(); current = e;
    const uint32_t t = kTable + 20 * kEffects[e].program, p = fw.u32(t + 12), x = fw.u32(t + 16);
    for (uint32_t a = 0; a < Mr2::kWords; ++a) dsp.setWord(a, 0);
    for (uint32_t a = Mr2::kFirst; a <= Mr2::kLast; ++a) dsp.setWord(a, fw.u32(p + 4 * (a - Mr2::kFirst)));
    if (x) for (uint32_t q = x; fw.u32(q) != 0xffffffff; q += 8) dsp.setEramField(fw.u32(q), dsp.eramAddress(fw.u32(q)), fw.u32(q + 4));
    return event(0, 0, 0) && event(1, uint32_t(kEffects[e].program), 0);
}
bool Engine::setKnob(int k, int v) {
    if (k < 0 || k > 2) return false;
    v = std::clamp(v, 0, 127); if (v == knobs[k]) return true;
    knobs[k] = v; if (current < 0) return true;
    return event(4, uint32_t(kEffects[current].program == 3 && k == 0 ? 3 : k), uint32_t(v));
}
void Engine::process(const float* il, const float* ir, float* ol, float* orr, int n) {
    for (int i = 0; i < n; ++i) {
        for (size_t t = 0; t < timers.size(); ) if (--timers[t].samples <= 0) { const Timer x = timers[t]; timers.erase(timers.begin() + long(t)); event(7, x.id, x.arg); t = 0; } else ++t;
        int32_t l, r; auto q = [](float x) { return int32_t(std::lrintf(std::clamp(std::isfinite(x) ? x : 0.f, -1.f, 1.f) * 8388607.f)); };
        dsp.process(q(il[i]), q(ir[i]), l, r);
        ol[i] = float(l) / 8388608.f; orr[i] = float(r) / 8388608.f;
    }
}
}
