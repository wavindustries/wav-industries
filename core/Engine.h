#pragma once
#include "Firmware.h"
#include "Mr2.h"
#include "V850.h"
#include <vector>
namespace sp303 {
struct EffectInfo { const char* name; uint8_t program; const char* knob[3]; };
extern const EffectInfo kEffects[26];
// Runs one SP-303 effect at the hardware's 44.1 kHz. Not thread-safe: call from the audio thread.
class Engine {
public:
    explicit Engine(const Firmware&);
    bool select(int effect);                       // index into kEffects; clears delay memory
    bool setKnob(int knob, int value);             // 0..2, 0..127
    void setTempo(double bpm);                     // used by Delay and Slicer
    const char* delayStepName() const;             // note value Delay is using, e.g. "T8."
    int knobValue(int k) const { return knobs[k]; }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);
    const char* lastError() const { return error.c_str(); }
    Mr2 dsp; V850 cpu;
private:
    const Firmware& fw; int current = -1, knobs[3] = {64, 64, 64}; double tempo = 120; std::string error;
    struct Timer { int64_t samples; uint32_t id, arg; }; std::vector<Timer> timers;
    bool event(uint32_t type, uint32_t a, uint32_t b);
    uint32_t parameter(uint32_t id, uint32_t sub) const;
    uint32_t barSamples() const { return uint32_t(105840000.0 / double(int(tempo * 10 + 0.5))); }
    int delayStep() const;
};
}
