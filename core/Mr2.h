#pragma once
// Interpreter for the Roland "MR2" effects DSP (TC203C040AF) as used by the SP-303.
// The instruction set was derived from the SP-303 v1.02 update; see docs/MR2_DSP.md
// for the evidence behind each rule and for what is still uncertain.
#include <cstdint>
#include <vector>
namespace sp303 {
class Mr2 {
public:
    static constexpr uint32_t kFirst = 0xdf, kLast = 0x1fc, kWords = 0x200;
    Mr2() : eram(0x10000, 0) { clear(); }
    void clear();
    void setWord(uint32_t a, uint32_t w) { if (a < kWords) { prog[a] = w & 0xffffff; dirty = true; } }
    uint32_t word(uint32_t a) const { return a < kWords ? prog[a] : 0; }
    void setCoef8(uint32_t a, int v) { if (a < kWords) prog[a] = (prog[a] & 0xffff00) | (uint32_t(v) & 255), live(a); }
    void setCoef15(uint32_t a, int v);                       // high byte at a, low 7 bits at a+1
    void setCoef15(uint32_t a, int v, unsigned shiftBits);
    void setEramField(uint32_t a, uint32_t address, unsigned mode);
    uint32_t eramAddress(uint32_t a) const;
    // One stereo sample, 24-bit signed full scale.
    void process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR);
private:
    struct Ins { uint8_t op, mem, kind; int8_t c; uint8_t sh, flags; int32_t imm; uint16_t target; uint8_t eStart; uint16_t eAddr; uint16_t eMask; bool used; };
    uint32_t prog[kWords] = {}; Ins ins[kWords] = {}; bool dirty = true;
    std::vector<int16_t> eram;
    int32_t iram[128] = {}; uint32_t ipos = 0, epos = 0;
    int32_t A = 0, B = 0, hA[3] = {}, hB[3] = {}, prevA = 0, R[3] = {}, ewl = 0, latch = 0, vofs = 0; unsigned hp = 0;
    void live(uint32_t a); void decode();
};
}
