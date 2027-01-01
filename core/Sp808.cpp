#include "Sp808.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace sp808 {
namespace {
constexpr uint32_t kPatch = 0x480000, kPrograms = 0x403002, kSizes = 0x157860, kPatchTable = 0x1576bc, kData = 0x16a9e6, kDataRam = 0x403000, kDataSize = 0x2d9,
    kSystem = 0x1528c1, kSystemWords = 0x3a, kShadow = 0x410f62, kEffectStart = 0x3c, kAlgBlocks = 0x15d4ba, kBlocks = 0x15d55a, kFirstParam = 50, kTempo = 0x421d8c;
bool vlq(const uint8_t* d, size_t n, size_t& p, uint32_t& v) { v = 0; for (int i = 0; i < 4 && p < n; ++i) { const uint8_t b = d[p++]; v = v << 7 | (b & 127); if (!(b & 128)) return true; } return false; }
float toFloat(uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }
uint32_t toBits(double x) { const float f = float(x); uint32_t b; std::memcpy(&b, &f, 4); return b; }
std::string trim(std::string s) { while (!s.empty() && (s.back() == ' ' || s.back() == 0)) s.pop_back(); size_t i = 0; while (i < s.size() && s[i] == ' ') ++i; return s.substr(i); }
}
bool Firmware::looksLike(const uint8_t* d, size_t n) { const char* t = "SP-808 Ver "; return n > 64 && !std::memcmp(d, "MThd", 4) && std::search(d, d + 64, t, t + 11) != d + 64; }
bool Firmware::addMidiFile(const uint8_t* d, size_t n, std::string& err) {
    if (!looksLike(d, n)) { err = "not an SP-808 update file"; return false; }
    if (image.empty()) image.assign(0x6b000, 0xff);
    const char* t = "1.050"; if (std::search(d, d + 64, t, t + 5) == d + 64) { err = "only SP-808 Ver.1.050 is supported"; return false; }
    size_t p = 22; unsigned part = 0;
    while (p < n) {
        uint32_t dt, len; if (!vlq(d, n, p, dt) || p >= n) break; const uint8_t s = d[p++];
        if (s == 0xff) { if (p >= n) break; const uint8_t type = d[p++]; if (!vlq(d, n, p, len) || len > n - p) break; p += len; if (type == 0x2f) break; continue; }
        if (s != 0xf0) { err = "unexpected MIDI event"; return false; }
        if (!vlq(d, n, p, len) || len > n - p) break;
        const uint8_t* b = d + p; p += len;
        // 41 dev 7c 12 | 3-byte kind | 5-nibble address | groups of 7 bytes then their high bits | sum F7
        if (len < 14 || b[0] != 0x41 || b[2] != 0x7c || b[3] != 0x12) continue;
        unsigned c = 0; for (uint32_t i = 4; i + 1 < len; ++i) c += b[i]; if (c & 127) { err = "SysEx checksum error"; return false; }
        if (b[4] == 1 && b[5] == 2) { part = 1u << (b[12] & 7); continue; }
        if (b[4] || b[5] || b[6] != 1) continue;
        uint32_t a = 0; for (int i = 7; i < 12; ++i) a = a << 4 | (b[i] & 15u);
        for (uint32_t i = 12; i + 2 < len; i += 8) { const uint32_t g = std::min<uint32_t>(8, len - 2 - i) - 1, h = b[i + g];
            for (uint32_t j = 0; j < g; ++j) { const uint8_t v = uint8_t(b[i + j] | (h >> (6 - j) & 1) << 7); if (a < image.size()) image[a] = v; ++a; sum += v; ++count; } }
    }
    if (!part) { err = "incomplete SP-808 update file"; return false; }
    if (parts & part) { err = "the same SP-808 file was given twice"; return false; }
    parts |= part;
    if (valid() && (count != 437451 || sum != 0x1c0d796)) { parts = 0; err = "the SP-808 update is damaged"; return false; }
    return true;
}
float Macro::position() const { return max == min ? 0.f : std::clamp(float(value - min) / float(max - min), 0.f, 1.f); }
int Macro::at(float x) const { return std::fabs(x - position()) < 1e-4f ? value : int(std::lround(min + double(x) * (max - min))); }
std::string Macro::text(float x) const {
    const int v = at(x), lo = std::min(min, max); char b[32];
    if (const int i = v - lo; i >= 0 && size_t(i) < labels.size()) return labels[size_t(i)];
    switch (unit) {
    case 1: std::snprintf(b, sizeof b, "%d dB", v); break;      case 2: case 0x32: std::snprintf(b, sizeof b, "%d ms", v); break;
    case 3: std::snprintf(b, sizeof b, "%.1f s", v / 10.0); break; case 4: std::snprintf(b, sizeof b, "%d Hz", v * 10); break;
    case 5: std::snprintf(b, sizeof b, "%.1f kHz", v / 10.0); break; case 6: std::snprintf(b, sizeof b, "%d m", v); break; case 7: std::snprintf(b, sizeof b, "%d deg", v); break;
    case 0x40: { static const char* n[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; std::snprintf(b, sizeof b, "%s%d", n[unsigned(v) % 12], v / 12 - 1); break; }
    default: std::snprintf(b, sizeof b, "%d", v); }
    return b;
}
bool Macro::parse(const std::string& t, float& x) const {
    if (param < 0 || min == max) return false;
    const int lo = std::min(min, max); double v = std::atof(t.c_str()); bool named = false;
    for (size_t i = 0; i < labels.size(); ++i) if (labels[i] == t) { v = lo + int(i); named = true; }
    if (!named && unit == 0x40) { for (int k = lo; k <= std::max(min, max); ++k) if (text(float(k - min) / float(max - min)) == t) v = k; }
    else if (!named) v *= unit == 3 || unit == 5 ? 10 : unit == 4 ? 0.1 : 1;
    x = std::clamp(float((v - min) / (max - min)), 0.f, 1.f); return true;
}

Engine::Engine(const Firmware& f) : cpu(f.image), fw(f) {
    installHost(); cpu.reset();
    for (uint32_t i = 0; i < kDataSize; ++i) cpu.wr8(kDataRam + i, cpu.rd8(kData + i));
    cpu.wr8(0x4225b2, 1);                       // 44.1 kHz
    cpu.wr16(kTempo, 12000);
    if (!run(0x108756)) return;                 // chip set-up
    for (uint32_t i = 0; i < kSystemWords; ++i) {
        const uint32_t a = kSystem + 3 * i, b0 = cpu.rd8(a), b1 = cpu.rd8(a + 1), b2 = cpu.rd8(a + 2);
        dsp.setWord(i, b0 | b1 << 8 | b2 << 16); cpu.wr32(kShadow + 4 * i, b0 << 24 | b1 << 16 | b2 << 8);
    }
    readPresets();
}
void Engine::installHost() {
    cpu.ioRead = [this](uint32_t a) -> uint8_t { 
        if (a != 0xc00006) return 0;
        // The delay cross-fades between two taps and the CPU waits for the fade to finish; let the DSP run meanwhile.
        for (int i = 0, l, r; i < 2000 && !dsp.fadeStatus(); ++i) dsp.process(0, 0, l, r);
        return dsp.fadeStatus() ? dsp.fadeStatus() : 1; };
    cpu.ioWrite = [this](uint32_t a, uint8_t v) { if (a >= 0xc00000 && a < 0xc04000) dsp.hostWrite(a & 0x3fff, v); };
    auto& h = cpu.hooks;
    h[0x10985a] = [](H8s& c) { c.s16(0, 1); };                                  // chip ready
    h[0x400220] = [](H8s& c) { const uint32_t n = std::min<uint32_t>(c.rd32(c.er[7] + 4), H8s::kRamSize); for (uint32_t i = 0; i < n; ++i) c.wr8(c.er[0] + i, c.r8(9)); };
    // Maths routines that live in the processor's own ROM. Identified from how the filter design code uses them.
    auto fn = [&h](uint32_t a, double (*g)(double)) { h[a] = [g](H8s& c) { c.wr32(c.rd32(c.er[7] + 4), toBits(g(double(toFloat(c.er[0]))))); }; };
    fn(0x400558, [](double x) { return std::sqrt(x); }); fn(0x400568, [](double x) { return std::pow(10.0, x); }); fn(0x400570, [](double x) { return std::log10(x); });
    fn(0x40057c, [](double x) { return std::sin(x); });  fn(0x400580, [](double x) { return std::cos(x); });       fn(0x400584, [](double x) { return std::tan(x); });
    h[0x40056c] = [](H8s& c) { c.wr32(c.rd32(c.er[7] + 4), toBits(std::pow(double(toFloat(c.er[0])), double(toFloat(c.er[1]))))); };
    h[0x400588] = [](H8s& c) { const double x = toFloat(c.rd32(c.er[7] + 8)); uint64_t b; std::memcpy(&b, &x, 8); const uint32_t d = c.rd32(c.er[7] + 4); c.wr32(d, uint32_t(b >> 32)); c.wr32(d + 4, uint32_t(b)); };
    h[0x40058c] = [](H8s& c) { const uint64_t b = uint64_t(c.rd32(c.er[7] + 8)) << 32 | c.rd32(c.er[7] + 12); double x; std::memcpy(&x, &b, 8); c.wr32(c.rd32(c.er[7] + 4), toBits(x)); };
}
bool Engine::run(uint32_t f) {
    const uint32_t sp = cpu.er[7]; const bool ok = cpu.call(f); cpu.er[7] = sp;
    if (!ok) error = "SP-808 code stopped at " + std::to_string(cpu.lastPc());
    return ok;
}
void Engine::readPresets() {
    for (int p = 1; p < 99; ++p) {
        cpu.er[0] = uint32_t(p); cpu.er[1] = kPatch; if (!run(0x1080f0)) return;
        const unsigned alg = cpu.rd16(kPatch); if (alg >= 20) continue;
        Preset r; r.index = p; for (int i = 0; i < 10; ++i) r.name += char(cpu.rd8(kPatch + 2 + uint32_t(i)));
        r.name = trim(r.name); if (r.name.compare(0, 3, "SY:") == 0) continue;
        struct Ref { uint32_t rec; }; std::vector<Ref> params; const unsigned nb = std::min<unsigned>(cpu.rd8(kAlgBlocks + 8 * alg), 7);
        for (unsigned b = 0; b < nb; ++b) { const uint32_t d = kBlocks + 24u * cpu.rd8(kAlgBlocks + 8 * alg + 1 + b), q = w32(d + 20); const unsigned n = cpu.rd8(d + 17); std::string name;
            for (uint32_t i = 0; i < 12; ++i) name += char(cpu.rd8(d + 4 + i));
            name = trim(name); if (!name.empty()) r.blocks += (r.blocks.empty() ? "" : " > ") + name;
            for (unsigned k = 0; k < n && n < 0x4f; ++k) params.push_back({q + 30 * k}); }
        for (uint32_t m = 0; m < 6; ++m) { Macro& x = r.macros[m]; const uint32_t t = kPatch + 2 * (7 + 3 * m); const int k = int16_t(cpu.rd16(t));
            if (k < 0 || size_t(k) >= params.size()) continue;
            bool twice = false; for (uint32_t o = 0; o < m; ++o) twice |= r.macros[o].param == k;      // the panel and beam often share a parameter; one knob is enough here
            if (twice) continue;
            x.param = k; x.min = int16_t(cpu.rd16(t + 2)); x.max = int16_t(cpu.rd16(t + 4)); x.value = int16_t(cpu.rd16(kPatch + 2 * (kFirstParam + uint32_t(k)))); x.unit = cpu.rd8(params[size_t(k)].rec + 23);
            // indented names belong to the group named above them ("LFO1 Rate", "     Depth")
            for (uint32_t i = 0; i < 10; ++i) x.name += char(cpu.rd8(params[size_t(k)].rec + i));
            if (x.name[0] == ' ') { x.name.clear(); for (uint32_t i = 0; i < 6; ++i) x.name += char(cpu.rd8(params[size_t(k)].rec + 11 + i)); }
            x.name = trim(x.name); readLabels(x, params[size_t(k)].rec); }
        list.push_back(std::move(r));
    }
}
// Parameters with a handful of settings have names; the original display routine supplies them.
void Engine::readLabels(Macro& x, uint32_t rec) {
    if (x.unit == 0x20 && x.name != "Mode") { x.labels = {"Off", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2T", "1/2", "1/2.", "1 bar", "2 bars", "3 bars", "4 bars"}; return; }
    const int lo = std::min(x.min, x.max), hi = std::max(x.min, x.max); if (hi == lo || hi - lo > 31) return;
    std::vector<std::string> l; bool words = false;
    for (int v = lo; v <= hi; ++v) { cpu.er[0] = uint16_t(int16_t(v)); cpu.er[1] = kPatch; if (!run(w32(rec + 26))) { error.clear(); return; }
        std::string t; for (uint32_t p = cpu.er[0]; t.size() < 9; ++p) { const uint8_t c = cpu.rd8(p); if (!c) break; if (c < 32 || c > 126) return; t += char(c); }
        if (t.empty() || t.size() > 5) return;                  // numbers, which are formatted by code outside the update
        words |= t.find_first_not_of("0123456789 .+-") != std::string::npos || x.unit == 8; t = trim(t); t.erase(std::remove(t.begin(), t.end(), ' '), t.end()); l.push_back(x.unit == 8 ? t + " bit" : t); }
    if (words) x.labels = std::move(l);
}
bool Engine::select(int i) {
    if (i < 0 || size_t(i) >= list.size()) { error = "no such preset"; return false; }
    current = -1; error.clear(); dsp.clearMemory(); for (uint32_t k = kEffectStart; k < Esp2::kWords; ++k) dsp.setWord(k, 0);
    cpu.er[0] = uint32_t(list[size_t(i)].index); cpu.er[1] = kPatch; if (!run(0x1080f0)) return false;
    const uint32_t alg = cpu.rd16(kPatch), sp = cpu.er[7];
    cpu.push32(w32(kPrograms + 4 * alg)); cpu.er[0] = kEffectStart << 16 | 1; cpu.er[1] = cpu.rd16(kSizes + 2 * alg);
    const bool up = run(0x1096d2); cpu.er[7] = sp; if (!up) return false;
    cpu.er[0] = 0; cpu.er[1] = kPatch; if (!run(0x108484)) return false;          // apply every parameter
    for (uint32_t c : {0x01001074u, 0x010010acu}) { cpu.er[0] = c; if (!run(0x108936)) return false; }   // open the output fades
    current = i; for (size_t m = 0; m < 6; ++m) { applied[m] = list[size_t(i)].macros[m].value; target[m] = list[size_t(i)].macros[m].position(); }
    pending = tempoChanged = false;
    return true;
}
bool Engine::setParam(int k, int v) {
    if (current < 0 || k < 0 || k > 77) return false;
    cpu.er[0] = uint32_t(uint16_t(int16_t(v))) << 16 | uint32_t(kFirstParam + uint32_t(k)); cpu.er[1] = kPatch; return run(0x1082a6);
}
bool Engine::applyMacro(int m, float x) {
    const Macro& a = list[size_t(current)].macros[size_t(m)]; if (a.param < 0) return true;
    const int v = a.at(x);
    if (v == applied[size_t(m)]) return true;
    applied[size_t(m)] = v; return setParam(a.param, v);
}
void Engine::setMacro(int m, float x) { if (m >= 0 && m < 6) { target[size_t(m)] = std::clamp(std::isfinite(x) ? x : 0.f, 0.f, 1.f); pending = true; } }
void Engine::setTempo(double bpm) {
    bpm = std::clamp(std::isfinite(bpm) && bpm > 0 ? bpm : 120.0, 20.0, 500.0); if (std::fabs(bpm - tempo) < 0.01) return;
    tempo = bpm; cpu.wr16(kTempo, uint16_t(std::lround(bpm * 100))); tempoChanged = true;
}
void Engine::applyPending() {
    if (!pending && !tempoChanged) return;
    if (current < 0) { pending = tempoChanged = false; return; }
    for (size_t m = 0; m < 6; ++m) { if (dsp.usesFade() && !dsp.fadeStatus()) return; if (!applyMacro(int(m), target[m])) { pending = false; return; } }
    pending = false;
    if (tempoChanged) { if (dsp.usesFade() && !dsp.fadeStatus()) return; tempoChanged = false; cpu.er[0] = 3; cpu.er[1] = kPatch; run(0x1082a6); }
}
void Engine::process(const float* il, const float* ir, float* ol, float* orr, int n) {
    auto q = [](float x) { return int32_t(std::lrintf(std::clamp(std::isfinite(x) ? x : 0.f, -1.f, 1.f) * 8388607.f)); };
    for (int i = 0; i < n; ++i) { if (!(sinceUpdate++ & 31)) applyPending(); int32_t l, r; dsp.process(q(il[i]), q(ir[i]), l, r); ol[i] = float(l) / 8388608.f; orr[i] = float(r) / 8388608.f; }
}
}
