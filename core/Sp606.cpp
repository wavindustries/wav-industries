#include "Sp606.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace sp606 {
namespace {
// Addresses in the v1.09 image.
constexpr uint32_t kStore = 0xbffd14, kPath = 0xbffcc0, kStack = 0xcf0000, kMessage = 0xcf8000,
    kFill = 0x995be2, kRanges = 0x995c16, kPut = 0x994338, kRangeTable = 0x933ddc, kEffectParams = 0xb292f0, kLabels = 0xb3aa30,
    kLoadCommon = 0x95d2e4, kMakeSlot = 0x9975a8, kSetSlot = 0x997808, kTempoSlot = 0x997aaa, kTickSlot = 0x997ae6, kPadSlot = 0x997b8a, kClock = 0x933da4, kBpm = 0xbffcd4, kClockRate = 0xbffcd8,
    kSleep = 0x99382a, kSleepSamples = 0x9938ce, kPause = 0x954a20, kRunning = 0x933da0, kFilterTypes = 0xb25894, kSlotClass = 0xbff9c4, kNoEffect = 0x933bcc, kWiper = 0x9332cc;
constexpr uint64_t kHash = 0xfb57ad6d012d014dull;
constexpr int kPadNumber = 100;         // a text format of our own
constexpr uint32_t kSteps = 0x900;      // the clock: 96 steps to the quarter note, wrapping after six bars
struct List { int format; uint32_t at, map; };      // a list of texts and, for some, the table that maps 0..127 onto it
constexpr List kLists[] = {{3, 0xb37b10, 0xb288f0}, {4, 0xb37b50, 0xb284f0}, {6, 0xb37b20, 0xb28af0}, {7, 0xb37b28, 0xb28ef0}, {8, 0xb37b30, 0xb27cf0}, {9, 0xb37b18, 0xb280f0}, {10, 0xb37b48, 0xb282f0}, {11, 0xb37b38, 0xb28cf0}, {12, 0xb37b40, 0xb290f0}, {13, 0xb37b58, 0}, {16, 0xb37b60, 0}, {18, 0xb37b70, 0},
    {19, 0xb37b68, 0}, {20, 0xb37b78, 0}, {21, 0xb37b80, 0}, {22, 0xb37b88, 0xb286f0}, {23, 0xb37b90, 0}, {24, 0xb37b98, 0}, {26, 0xb37ba0, 0}, {28, 0xb37ba8, 0xb27ef0}, {29, 0xb37bb0, 0}, {30, 0xb37b68, 0xb27cf0}};
uint32_t rd(const Firmware& f, uint32_t a) { const uint32_t o = a - Firmware::kBase; if (o > Firmware::kUsed - 4) return 0; const uint8_t* p = f.image.data() + o; return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
std::string text(const Firmware& f, uint32_t a) {
    std::string s; for (uint32_t o = a - Firmware::kBase; o < Firmware::kUsed && f.image[o] && s.size() < 32; ++o) s += f.image[o] >= 32 && f.image[o] < 127 ? char(f.image[o]) : ' ';
    const auto b = s.find_first_not_of(' '), e = s.find_last_not_of(' '); return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}
}
bool Firmware::looksLike(const uint8_t* d, size_t n) { return n == 0x3f0000 && d && d[0] == 0xae && d[1] == 0x3c && d[2] == 0xa7 && d[3] == 0; }
bool Firmware::load(const uint8_t* d, size_t n, std::string& e) {
    if (!looksLike(d, n)) { e = "not an SP-606 update file"; return false; }
    uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 1099511628211ull;      // FNV-1a of the whole file
    if (h != kHash) { e = "only the SP-606 v1.09 update is supported"; return false; }
    image.assign(d, d + kUsed); return true;
}
const char* const kEffectNames[kEffectCount] = {
    "Filter + Drive", "Reverb", "Delay", "Tape Echo", "Isolator", "Compressor", "Lo-Fi Processor", "Guitar Amp Sim",
    "Overdrive", "Pitch Shifter", "Feedback Ripper", "Reverse", "Tumbling", "Flanger", "Step Flanger", "BPM Auto Pan",
    "Auto Pan", "BPM Tremolo", "Tremolo", "BPM Slicer + Flanger", "Slicer + Flanger", "Rotary", "Chorus", "Phaser",
    "Step Phaser", "Ring Modulator", "Stereoizer", "Space-D", "Low Boost", "Equalizer", "Radio Tuning", "Vinyl Simulator",
    "Gate", "Noise Generator", "Enhancer", "Distortion", "Fuzz", "Wah", "Center Canceler", "Chromatic Pitch Shifter",
    "Voice Transformer", "Octave", "Subsonic", "Oscillator", "Enveloper", "Stereo Limiter", "Stereo Compressor", "Overdrive 2",
    "Distortion 2", "Lo-Fi Comp 2", "Lo-Fi Noise", "Lo-Fi Radio", "Phonograph", "Tel Filter", "Tremolo/Pan", "Gated Reverb",
    "Tape Echo 2", "Lo-Fi Delay (BPM)", "Lo-Fi Delay", "Modulation Delay", "Stereo Delay", "Feedback Pitch Shifter", "2-Voice Pitch Shifter", "Time Slice Delay",
    "Isolator 2", "Hexa Chorus", "Super Filter", "Stereo Auto Wah 2", "Formant Filter", "Phaser (Mono)", "BPM Phaser", "Ring Modulator 2",
    "Tremolo Chorus", "BPM Chorus", "BPM Flanger", "Shuffle Delay", "Shuffle Delay (BPM)", "Loop Delay", "Slicer", "Step Filter",
    "Spectrum", "Stereo EQ"};
std::vector<Param> parameters(const Firmware& f, int e) {
    std::vector<Param> v; if (!f.valid() || e < 0 || e >= kEffectCount) return v;
    const uint32_t first = rd(f, kEffectParams + 8 * uint32_t(e)), last = rd(f, kEffectParams + 4 + 8 * uint32_t(e)), list = rd(f, kLabels + 8 * uint32_t(e)), named = rd(f, kLabels + 4 + 8 * uint32_t(e)) & 0xffff;
    for (uint32_t i = first; i <= last && v.size() < size_t(kMaxParams); ++i) {
        Param p; const uint32_t r = kRangeTable + 12 * i; p.def = int16_t(rd(f, r)); p.lo = int16_t(rd(f, r + 4)); p.hi = int16_t(rd(f, r + 8));
        if (i - first < named) { p.name = text(f, rd(f, list + 8 * (i - first))); p.format = int16_t(rd(f, list + 8 * (i - first) + 4)); }
        p.used = p.hi > p.lo; if (e == 43 && i - first == 3) { p.name = "PAD"; p.format = kPadNumber; } if (p.name == "TRIGER") p.name = "TRIGGER"; v.push_back(p);
    }
    return v;
}

std::string valueText(const Firmware& f, const Param& p, int v) {
    auto sign = [](int x) { return (x > 0 ? "+" : "") + std::to_string(x); };
    for (const List& l : kLists) if (l.format == p.format) {
        int i = l.map ? int(rd(f, l.map + 4 * uint32_t(v & 127))) : v; const uint32_t at = rd(f, l.at); const int n = int(rd(f, l.at + 4) & 0xffff);
        return i >= 0 && i < n ? text(f, rd(f, at + 4 * uint32_t(i))) : std::to_string(v); }
    switch (p.format) {
    case 0: return v <= 0 ? "Dry" : v >= 127 ? "Wet" : sign(v - 64);
    case 1: return sign(v - 64);
    case 2: return v == 64 ? "C" : v < 64 ? "L" + std::to_string(64 - v) : "R" + std::to_string(v - 64);
    case kPadNumber: return "Pad " + std::to_string(1 + v / 8);
    case 14: return std::to_string(100 - v) + ":" + std::to_string(v);
    case 15: return std::to_string((v - 49) * 2) + "%";
    case 17: return std::to_string(v * 2) + " deg";
    case 25: return sign(v - 24);
    case 27: { static const char* const n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; return n[(v % 12 + 12) % 12] + std::to_string(v / 12 - 1); }
    default: return std::to_string(v); }
}
bool followsTempo(int e) { for (int t : {2, 10, 11, 14, 15, 17, 19, 24, 57, 59, 60, 63, 66, 67, 68, 70, 73, 74, 76, 78, 79}) if (t == e) return true; return false; }
bool usesPads(int e) { return e == 43 || e == 44; }
Engine::Engine(const Firmware& f) : fw(f), cpu(f.image, Firmware::kBase, 0x930000, 0x3d0000, kStack, 0x950000, 0xa8a000) {
    dsp.setPorts(0x03, 0x0b, 0x07, 0x0a);                               // the two shared cells the mixer fills for effect slot 1, and that slot's output
    cpu.ioRead = [this](uint32_t a, unsigned bytes) -> uint32_t { uint32_t v = 0; if (a - 0xfc00000u < 0x4000) for (unsigned i = 0; i < bytes; ++i) v |= uint32_t(dsp.hostRead(a + i - 0xfc00000u)) << (8 * i); return v; };
    cpu.ioWrite = [this](uint32_t a, uint32_t v, unsigned bytes) { if (a - 0xfc00000u < 0x4000) for (unsigned i = 0; i < bytes; ++i) dsp.hostWrite(a + i - 0xfc00000u, uint8_t(v >> (8 * i))); };
    using C = sp303::V850; auto& h = cpu.hooks;
    h[kPause] = [](C&) {};                                              // microseconds, for the chip's bus
    h[kSleep] = [this](C& c) { sleep(int(double(c.r[6] & 0xffff) * 44.1)); };
    h[kSleepSamples] = [this](C& c) { sleep(int(c.r[6] & 0xffff)); };
}
// The firmware often changes something, waits for the DSP and goes on. While playing, the CPU is suspended and the audio runs; while loading, the DSP is run on silence.
void Engine::sleep(int n) {
    n = std::max(1, n);
    if (loading) {
        const uint32_t type = cpu.rd32(kSlotClass); if (type == kNoEffect || type == kWiper) return;      // silencing and wiping memory that is already clear
        int32_t l, r; for (int i = std::min(n, 4410); i > 0; --i) dsp.process(0, 0, l, r); } else { wait = n; cpu.suspend(); }
}
bool Engine::check(bool ok) { if (!ok) { char t[64]; std::snprintf(t, sizeof t, "SP-606 code stopped at %x", unsigned(cpu.lastPc())); error = t; current = -1; } return ok; }
bool Engine::call(uint32_t f, std::initializer_list<uint32_t> args) { uint32_t i = 6; for (uint32_t a : args) cpu.r[i++] = a; return check(cpu.call(f, args.size() ? *args.begin() : 0)); }
// Every effect starts from a freshly booted machine, so a set always reloads the same way.
void Engine::boot() {
    if (!bootMemory.empty()) { cpu.restore(bootMemory); dsp = bootDsp; }
    else { powerUp(); if (!error.empty()) return; bootMemory = cpu.memory(); bootDsp = dsp; }
    call(kPut, {kStore, 10, uint32_t(tempo)}); cpu.wr32(kBpm, uint32_t(tempo));
    for (uint32_t s = 0; s < 2; ++s) call(kMakeSlot, {kStore, s});
}
void Engine::powerUp() {
    dsp.reset(); cpu.reset(); cpu.copyIn(Firmware::kBase, fw.image);
    cpu.wr32(kClockRate, 1); cpu.wr32(kRunning, 1);                      // 44.1 kHz; operating system up
    call(kFill, {kStore}); call(kRanges, {kStore});
    for (uint32_t i = 0; i < 0x2e; ++i) call(kPut, {kStore, i, uint32_t(int32_t(int16_t(cpu.rd16(kRangeTable + 12 * i))))});
    call(kLoadCommon, {kPath}); dsp.setWord(0x2f6, 0);                   // without the idle jump at the end, the interpreter can stop early
}
uint32_t Engine::message() {
    const int skip = current == 80 ? 3 : 0;                             // Spectrum is not on the machine's menu and its table lists three dummies its code does not expect
    cpu.wr16(kMessage, uint16_t(count - skip)); for (int i = skip; i < count; ++i) {
        uint32_t v = uint32_t(value[size_t(i)]);
        if (current == 66 && i == 4) { uint32_t k = 0; while (k < 127 && cpu.rd32(kFilterTypes + 4 * k) != v) ++k; v = k; }      // likewise Super Filter: the code wants 0-127 where the table offers 0-3
        cpu.wr16(kMessage + 2 + 2 * uint32_t(i - skip), uint16_t(v)); }
    return kMessage;
}
bool Engine::select(int e, const int* v, int n) {
    if (e < 0 || e >= kEffectCount) { error = "no such effect"; return false; }
    error.clear(); loading = true; wait = 0; dirty = tempoChanged = padChanged = false; tick = lastTick = -1; current = e;
    info = parameters(fw, e); count = int(info.size());
    for (int i = 0; i < count; ++i) value[size_t(i)] = std::clamp(v && i < n ? v[i] : info[size_t(i)].def, info[size_t(i)].lo, std::max(info[size_t(i)].lo, info[size_t(i)].hi));
    boot(); if (current == e) call(kSetSlot, {kStore, 0, uint32_t(e), message()});
    if (e == 43 && value[8]) playOscillator();
    loading = false; return current == e;
}
void Engine::setParam(int i, int v) { if (i < 0 || i >= count) return; v = std::clamp(v, info[size_t(i)].lo, std::max(info[size_t(i)].lo, info[size_t(i)].hi)); if (v != value[size_t(i)]) { value[size_t(i)] = v; dirty = true; if (current == 43 && (i == 3 || i == 8)) playOscillator(); } }
// The Oscillator only sounds from the pads. Its table also has a trigger switch and a pitch its code ignores, so those play the pads here.
void Engine::playOscillator() { setPad(1 + value[3] / 8, value[8] ? std::max(1, value[10] ? value[10] : 100) : 0); }
void Engine::setPad(int number, int v) { if (!usesPads(current)) return; if (v > 0) pad = 3 + std::clamp(number, 1, 16); velocity = std::clamp(v, 0, 127); padChanged = true; }
void Engine::setTempo(double b) { const int t = int(std::lround(std::clamp(std::isfinite(b) && b > 0 ? b : 120.0, 40.0, 200.0))); beatStep = std::clamp(std::isfinite(b) && b > 0 ? b : 120.0, 20.0, 999.0) / 60 / 44100; if (t != tempo) { tempo = t; tempoChanged = true; } }
void Engine::setPosition(double q, bool on) { playing = on && std::isfinite(q); if (playing) beat = q; }
void Engine::pump() {
    if (current < 0) return;
    if (playing) { const double c = std::floor(beat * 96 + 1e-6); tick = int(c - std::floor(c / kSteps) * kSteps); beat += beatStep; }
    if (cpu.suspended()) { if (--wait > 0) return; if (!check(cpu.resume()) || cpu.suspended()) return; }
    if (dirty) { dirty = false; call(kSetSlot, {kStore, 0, uint32_t(current), message()}); return; }
    if (padChanged) { padChanged = false; call(kPadSlot, {kStore, 0, uint32_t(pad), uint32_t(velocity)}); return; }
    if (tempoChanged) { tempoChanged = false; if (call(kPut, {kStore, 10, uint32_t(tempo)})) { cpu.wr32(kBpm, uint32_t(tempo)); call(kTempoSlot, {kStore, 0}); } return; }
    if (playing && tick != lastTick) { lastTick = tick; cpu.wr32(kClock, uint32_t(tick)); call(kTickSlot, {kStore, 0}); }
}
void Engine::process(const float* il, const float* ir, float* ol, float* orr, int n) {
    auto q = [](float x) { return int32_t(std::lrintf(std::clamp(std::isfinite(x) ? x : 0.f, -1.f, 1.f) * 8388607.f)); };
    for (int i = 0; i < n; ++i) { pump(); int32_t l, r; dsp.process(q(il[i]), q(ir[i]), l, r); ol[i] = float(l) / 8388608.f; orr[i] = float(r) / 8388608.f; }
}
}
