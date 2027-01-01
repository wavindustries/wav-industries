#pragma once
// Minimal NEC V850E interpreter: just enough to run the firmware's effect
// parameter functions. Host calls are intercepted by address.
#include "Firmware.h"
#include <functional>
#include <unordered_map>
namespace sp303 {
class V850 {
public:
    explicit V850(const Firmware& f) : fw(f), ram(kRamSize, 0) { reset(); }
    static constexpr uint32_t kRamBase = 0x300000, kRamSize = 0x200000, kGp = 0x400000, kSp = 0x4f0000, kExit = 0xfffffff0;
    uint32_t r[32] = {};
    std::unordered_map<uint32_t, std::function<void(V850&)>> hooks;
    void reset();
    bool call(uint32_t address, uint32_t arg0);         // false: illegal opcode or runaway
    uint32_t lastPc() const { return pc; }
    uint8_t  rd8 (uint32_t a) const;
    uint16_t rd16(uint32_t a) const { return uint16_t(rd8(a) | rd8(a + 1) << 8); }
    uint32_t rd32(uint32_t a) const { return rd16(a) | uint32_t(rd16(a + 2)) << 16; }
    void wr8 (uint32_t a, uint8_t v) { a -= kRamBase; if (a < kRamSize) ram[a] = v; }
    void wr16(uint32_t a, uint16_t v) { wr8(a, uint8_t(v)); wr8(a + 1, uint8_t(v >> 8)); }
    void wr32(uint32_t a, uint32_t v) { wr16(a, uint16_t(v)); wr16(a + 2, uint16_t(v >> 16)); }
private:
    const Firmware& fw; std::vector<uint8_t> ram; uint32_t pc = 0;
    bool Z = false, S = false, OV = false, CY = false;
    bool step(); bool cond(unsigned c) const;
    uint32_t add(uint32_t a, uint32_t b); uint32_t sub(uint32_t a, uint32_t b);
    void logic(uint32_t v) { Z = v == 0; S = v >> 31; OV = false; }
};
}
