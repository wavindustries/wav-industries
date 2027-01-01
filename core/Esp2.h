#pragma once
// Interpreter for the effects core ("core 1") of the Roland ESP2, TC170C140AF, as
// used by the SP-808 and the SP-606. Written for this project; the chip's behaviour was first
// documented by The Usual Suspects (see docs/SP808.md).
#include <cstdint>
#include <vector>
namespace sp808 {
class Esp2 {
public:
    static constexpr uint32_t kWords = 0x300, kActive = 756;
    Esp2() : eram(kEram, 0) { reset(); }
    void reset(); void clearMemory();
    void hostWrite(uint32_t address, uint8_t value);        // address within the chip, 0x0000-0x2007
    uint8_t hostRead(uint32_t address) const { return address < 4 ? uint8_t(latch >> (8 * address)) : 0; }     // never busy; a read request latches a word
    void setPorts(uint8_t inL, uint8_t inR, uint8_t outL, uint8_t outR) { port[0] = inL; port[1] = inR; port[2] = outL; port[3] = outR; }   // shared-memory inputs, internal-memory outputs
    void process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR);
    uint32_t word(uint32_t i) const { return prog[i & 0x3ff]; }
    void setWord(uint32_t i, uint32_t w);
    void writeIram(unsigned m, int32_t v) { at(m) = v; }
    uint8_t fadeStatus() const { return fade; }              // 1 = ramp at the bottom, 2 = at the top, 0 = still moving
    bool usesFade() const { return hasFade; }
    int32_t readIram(unsigned m) { return at(m); }
private:
    static constexpr uint32_t kEram = 1u << 18;
    struct Ins { uint32_t w; int32_t k; uint16_t target; uint8_t op, mem, sh, sub, field; int8_t c; bool toB, rep, fromB, ctl, hasK, nop; uint8_t coefWrite, simple; };
    struct Acc { int32_t v = 0, h[3] = {0, 0, 0}; };
    uint32_t prog[0x400] = {}, other[0x400] = {}, latch = 0; uint8_t port[4] = {0x71, 0x75, 0x13, 0x19}; Ins ins[0x400]; uint8_t cfg[8] = {}, stage[4] = {};
    int32_t iram[256] = {}, gram[256] = {}; uint32_t ipos = 0; std::vector<uint16_t> eram; uint32_t epos = 0;
    Acc A, B; unsigned hp = 0; int32_t R[8] = {}, last = 0; uint8_t lastTr = 0; bool lastMul = false;
    uint16_t skipPos = 0, skipNeg = 0; uint8_t cmpReady = 0, cmpValue = 0; bool cmpPending = false, cmpNeg = false;
    int32_t ewl = 0, erl = 0, vofs = 0;
    struct Tx { bool on = false, isShort = false; uint8_t mode = 0; int start = 0; uint32_t imm = 0, var = 0, addr = 0; uint16_t packed = 0; } next, cur; int nextCmd = 0; bool high = false; uint8_t fade = 0; bool hasFade = false; uint32_t used = 0;
    int32_t& at(unsigned m) { return iram[(m + ipos) & 255]; }
    int32_t& gat(unsigned m) { return gram[(m + ipos) & 255]; }
    int32_t coefficient(unsigned index, unsigned tr) const;
    void memory(int c, uint8_t field); void decode(uint32_t i);
};
}
