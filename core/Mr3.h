#pragma once
// Interpreter for the effects half of the Roland "MR3" DSP (TC220CCA0AF) as used by the SP-404.
// Worked out from the SP-404 v1.04 update by lining its programs up with the SP-303's; see docs/SP404.md.
#include <cstdint>
#include <vector>
namespace sp404 {
class Mr3 {
public:
    static constexpr uint32_t kWords = 0x200, kFirst = 0xcd, kDelay = 1u << 17;
    Mr3() : eram(kDelay, 0), line(kLine, 0) { for (uint32_t a = 0; a < kWords; ++a) decode(a); }
    void clear();                                                       // signal memory; the program stays
    void setWord(uint32_t a, uint32_t w);
    uint32_t word(uint32_t a) const { return prog[a & 0x1ff]; }
    void host(uint32_t command, uint32_t data);                         // the register interface the CPU uses
    void process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR);
    uint16_t report() const { return uint16_t(mail >> 8); }              // value a program sends to the CPU
    // Delay line kept in the sampler's main memory. Length in samples of its own rate, which is 1/divider of the DSP's.
    void setLine(unsigned length, unsigned divider);
    void clearLine();
private:
    static constexpr uint32_t kLine = 1u << 17;
    enum Kind : uint8_t { kNop, kMac, kCoef, kLowCoef, kLowImm, kShape, kFromLine, kLatch, kJump, kToLine, kLoad, kOffset, kReport, kOther };
    struct Ins { Kind kind; uint8_t mem, sh, reg, sub, eMode; bool toB, rep, store, abs, other, delay; int32_t c; int32_t imm; uint32_t addr; uint16_t target; };
    uint32_t prog[kWords] = {}; Ins ins[kWords] = {};
    std::vector<int32_t> eram, line; uint32_t lineW = 0, lineLen = 1, lineDiv = 2, lineN = 0; int32_t lineIn[2] = {}, lineOut[2] = {};
    int32_t iram[256] = {}; uint32_t ipos = 0, epos = 0;
    int32_t A = 0, B = 0, R[4] = {}, last = 0, latch = 0, vofs = 0, frac = 0, mail = 0;
    void decode(uint32_t a);
};
}
