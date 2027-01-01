#pragma once
// SP-606 v1.09 multi-effects: takes the user's own DCNAPL.BIN, runs its effect code on the V850 core and its effect programs on the ESP2 core.
#include "Esp2.h"
#include "V850.h"
#include <array>
#include <string>
#include <vector>
namespace sp606 {
struct Firmware {
    static constexpr uint32_t kBase = 0x931280, kUsed = 0x248000;
    std::vector<uint8_t> image;
    bool valid() const { return !image.empty(); }
    static bool looksLike(const uint8_t* data, size_t size);            // an SP-606 update, of any version
    bool load(const uint8_t* data, size_t size, std::string& error);
};
constexpr int kEffectCount = 82, kFactoryEffects = 45, kMaxParams = 28;     // the first 45 are on the machine's own menu
extern const char* const kEffectNames[kEffectCount];
struct Param { std::string name; int lo = 0, hi = 127, def = 0, format = -1; bool used = true; };
std::vector<Param> parameters(const Firmware&, int effect);                 // names, ranges and defaults as stored in the firmware
std::string valueText(const Firmware&, const Param&, int value);            // what the machine's display would show
bool followsTempo(int effect); bool usesPads(int effect);
class Engine {
public:
    explicit Engine(const Firmware&);
    bool select(int effect, const int* values, int count);              // values beyond count take the firmware's defaults
    void setParam(int i, int v);                                         // takes effect in process()
    void setPad(int number, int velocity);                               // 1..16, velocity 0 = release; for the two pad-played effects
    void setTempo(double bpm);
    void setPosition(double quarterNotes, bool playing);                 // lets tempo effects lock to the song, as they do to the pattern
    void process(const float* inL, const float* inR, float* outL, float* outR, int n);
    const std::string& lastError() const { return error; }
private:
    const Firmware& fw;
public:
    sp808::Esp2 dsp; sp303::V850 cpu;
private:
    std::vector<uint8_t> bootMemory; sp808::Esp2 bootDsp;               // the machine just after power-up
    std::string error; int current = -1, wait = 0, count = 0, tempo = 120; bool loading = false, dirty = false, tempoChanged = false, padChanged = false, playing = false; int pad = 4, velocity = 0;
    std::array<int, kMaxParams> value{}; std::vector<Param> info; double beat = 0, beatStep = 0; int lastTick = -1, tick = -1;
    bool check(bool ok); bool call(uint32_t f, std::initializer_list<uint32_t> args); void boot(); void powerUp(); void sleep(int samples); uint32_t message(); void pump(); void playOscillator();
};
}
