#pragma once
// SP-404 v1.04 effects: takes the user's own DCOAPL.BIN, runs its parameter code on the V850 core and its effect programs on an MR3 core.
#include "Mr3.h"
#include "V850.h"
#include <array>
#include <string>
#include <vector>
namespace sp404 {
struct Firmware {
    static constexpr uint32_t kBase = 0x6d4620, kUsed = 0x75000;
    std::vector<uint8_t> image;
    bool valid() const { return !image.empty(); }
    static bool looksLike(const uint8_t* data, size_t size);            // an SP-404 update, of any version
    bool load(const uint8_t* data, size_t size, std::string& error);
};
struct EffectInfo { const char* name; const char* knob[3]; };
constexpr int kEffectCount = 29;
extern const EffectInfo kEffects[kEffectCount];
class Engine {
public:
    explicit Engine(const Firmware&);
    bool select(int effect);
    void setKnob(int k, int v);                                          // 0..127; takes effect in process()
    void setTempo(double bpm);
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);
    const std::string& lastError() const { return error; }
private:
    const Firmware& fw;
public:
    Mr3 dsp; sp303::V850 cpu;
private:
    std::string error; int current = -1, knobs[3] = {64, 64, 64}; bool changed[3] = {}, tempoChanged = false, loading = false; double tempo = 120;
    int wait = 0; uint32_t ioData = 0; double lineOffset = 0; unsigned lineRate = 22050;
    void boot(); bool event(uint32_t type, int a = 0, int b = 0); bool check(bool ok); void writeTempo(); void writeKnob(int k); struct Later { int samples, id; }; std::vector<Later> later; int lineReady = 0; void pump();
    bool call(uint32_t f, std::initializer_list<uint32_t> args);
};
}
