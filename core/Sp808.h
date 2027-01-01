#pragma once
// SP-808 v1.050 effects: loads the user's own system update, runs the original preset and
// parameter code on an H8S interpreter and the original effect programs on an ESP2 core.
#include "Esp2.h"
#include "H8s.h"
#include <array>
#include <memory>
#include <string>
#include <vector>
namespace sp808 {
struct Firmware {
    static constexpr uint32_t kBase = 0x100000;
    std::vector<uint8_t> image;
    bool valid() const { return parts == 0xff; }
    static bool looksLike(const uint8_t* data, size_t size);            // is this one of the eight SP-808 update files?
    bool addMidiFile(const uint8_t* data, size_t size, std::string& error);
private:
    unsigned parts = 0; uint32_t sum = 0, count = 0;
};
// One of the six controls a patch assigns: a parameter and the range it covers (which may run backwards).
// labels, when present, name every value from the lower end up.
struct Macro { std::string name; int param = -1, min = 0, max = 0, value = 0; uint8_t unit = 0; std::vector<std::string> labels;
    float position() const; int at(float x) const; std::string text(float x) const; bool parse(const std::string&, float& x) const; };
struct Preset { int index; std::string name; std::string blocks; std::array<Macro, 6> macros; };
class Engine {
public:
    explicit Engine(const Firmware&);
    const std::vector<Preset>& presets() const { return list; }         // effect presets only; the synth patches are left out
    bool select(int i);                                                  // index into presets()
    void setMacro(int m, float position);                                // 0..1 over the range the preset assigns; takes effect in process()
    bool setParam(int param, int value);                                 // any parameter of the current algorithm
    void setTempo(double bpm);
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);
    const std::string& lastError() const { return error; }
    Esp2 dsp; H8s cpu;
private:
    const Firmware& fw; std::vector<Preset> list; int current = -1; double tempo = 120; std::string error; 
    std::array<int, 6> applied{}; std::array<float, 6> target{}; bool pending = false; uint32_t sinceUpdate = 0;
    uint32_t w32(uint32_t a) const { return cpu.rd32(a); }
    bool applyMacro(int m, float x); void applyPending(); bool tempoChanged = false; bool run(uint32_t f); void installHost(); void readPresets(); void readLabels(Macro&, uint32_t record);
};
}
