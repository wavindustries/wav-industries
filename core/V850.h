#pragma once
// Minimal NEC V850E interpreter: just enough to run the firmware's effect
// parameter functions. Host calls are intercepted by address.
#include "Firmware.h"
#include <functional>
#include <unordered_map>
namespace sp303 {
class V850 {
public:
    explicit V850(const Firmware& f) : rom(f.image.data()), romBase(Firmware::kBase), romSize(uint32_t(f.image.size())), codeLo(0x110000), codeHi(0x160000), ram(kRamSize, 0) { reset(); }
    // One flat RAM at ramAt with the program image copied into it; everything else goes to io.
    V850(const std::vector<uint8_t>& image, uint32_t loadAt, uint32_t ramAt, uint32_t ramBytes, uint32_t stack, uint32_t codeLow, uint32_t codeHigh);
    static constexpr uint32_t kRamBase = 0x300000, kRamSize = 0x200000, kGp = 0x400000, kSp = 0x4f0000, kExit = 0xfffffff0;
    uint32_t r[32] = {};
    std::unordered_map<uint32_t, std::function<void(V850&)>> hooks;
    std::function<uint32_t(uint32_t, unsigned)> ioRead; std::function<void(uint32_t, uint32_t, unsigned)> ioWrite;   // address, (value,) bytes
    void reset();
    void suspend() { paused = true; }                    // from a hook: call()/resume() return true with suspended() set
    bool suspended() const { return paused; }
    bool resume();
    void copyIn(uint32_t a, const std::vector<uint8_t>& bytes);         // straight into RAM
    const std::vector<uint8_t>& memory() const { return ram; }
    void restore(const std::vector<uint8_t>& saved) { reset(); if (saved.size() == ram.size()) ram = saved; }       // back to a saved memory()
    bool call(uint32_t address, uint32_t arg0);         // false: illegal opcode or runaway
    uint32_t lastPc() const { return pc; }
    uint8_t  rd8 (uint32_t a) const;
    uint16_t rd16(uint32_t a) const { if (ioRead && a - ramBase >= ram.size()) return uint16_t(ioRead(a, 2)); return uint16_t(rd8(a) | rd8(a + 1) << 8); }
    uint32_t rd32(uint32_t a) const { if (ioRead && a - ramBase >= ram.size()) return ioRead(a, 4); return rd16(a) | uint32_t(rd16(a + 2)) << 16; }
    void wr8 (uint32_t a, uint8_t v) { const uint32_t o = a - ramBase; if (o < ram.size()) ram[o] = v; else if (ioWrite) ioWrite(a, v, 1); }
    void wr16(uint32_t a, uint16_t v) { if (ioWrite && a - ramBase >= ram.size()) { ioWrite(a, v, 2); return; } wr8(a, uint8_t(v)); wr8(a + 1, uint8_t(v >> 8)); }
    void wr32(uint32_t a, uint32_t v) { if (ioWrite && a - ramBase >= ram.size()) { ioWrite(a, v, 4); return; } wr16(a, uint16_t(v)); wr16(a + 2, uint16_t(v >> 16)); }
private:
    const uint8_t* rom = nullptr; uint32_t romBase = 0, romSize = 0, codeLo, codeHi, ramBase = kRamBase, sp0 = kSp; std::vector<uint8_t> ram; uint32_t pc = 0; bool paused = false;
    bool run();
    bool Z = false, S = false, OV = false, CY = false;
    bool step(); bool cond(unsigned c) const;
    uint32_t add(uint32_t a, uint32_t b); uint32_t sub(uint32_t a, uint32_t b);
    void logic(uint32_t v) { Z = v == 0; S = v >> 31; OV = false; }
};
}
