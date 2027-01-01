#pragma once
// Minimal Hitachi H8S/2000 (advanced mode) interpreter for the SP-808's effect
// parameter code. Chip ports and system calls are routed to host callbacks.
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>
namespace sp808 {
class H8s {
public:
    static constexpr uint32_t kRom = 0x100000, kRam = 0x400000, kRamSize = 0x100000, kStack = 0x4f0000, kExit = 0xfffff0;
    explicit H8s(const std::vector<uint8_t>& image) : rom(image), ram(kRamSize, 0) {}
    uint32_t er[8] = {};
    std::unordered_map<uint32_t, std::function<void(H8s&)>> hooks;      // replace a routine; returns to the caller
    std::function<uint8_t(uint32_t)> ioRead; std::function<void(uint32_t, uint8_t)> ioWrite;
    void reset();
    bool call(uint32_t address, int budget = 20000000);
    void push32(uint32_t v) { er[7] -= 4; wr32(er[7], v); }
    uint8_t  rd8 (uint32_t a) const;
    uint16_t rd16(uint32_t a) const { return uint16_t(rd8(a) << 8 | rd8(a + 1)); }
    uint32_t rd32(uint32_t a) const { return uint32_t(rd16(a)) << 16 | rd16(a + 2); }
    void wr8 (uint32_t a, uint8_t v);
    void wr16(uint32_t a, uint16_t v) { wr8(a, uint8_t(v >> 8)); wr8(a + 1, uint8_t(v)); }
    void wr32(uint32_t a, uint32_t v) { wr16(a, uint16_t(v >> 16)); wr16(a + 2, uint16_t(v)); }
    uint16_t r16(unsigned n) const { return uint16_t(n < 8 ? er[n] : er[n - 8] >> 16); }       // 0-7 Rn, 8-15 En
    void s16(unsigned n, uint16_t v) { if (n < 8) er[n] = (er[n] & 0xffff0000u) | v; else er[n - 8] = (er[n - 8] & 0xffffu) | uint32_t(v) << 16; }
    uint8_t r8(unsigned n) const { return uint8_t(n < 8 ? er[n] >> 8 : er[n - 8]); }            // 0-7 RnH, 8-15 RnL
    void s8(unsigned n, uint8_t v) { if (n < 8) er[n] = (er[n] & 0xffff00ffu) | uint32_t(v) << 8; else er[n - 8] = (er[n - 8] & 0xffffff00u) | v; }
    uint32_t lastPc() const { return at; }
private:
    const std::vector<uint8_t>& rom; std::vector<uint8_t> ram; uint32_t pc = 0, at = 0;
    bool C = false, V = false, Z = false, N = false, H = false;
    uint16_t fetch() { const uint16_t v = rd16(pc); pc += 2; return v; }
    uint32_t fetch32() { const uint32_t h = fetch(); return h << 16 | fetch(); }
    bool step(); bool cond(unsigned c) const;
    void mov(uint32_t v, int bits) { N = v >> (bits - 1) & 1; Z = !(v & (bits == 32 ? ~0u : (1u << bits) - 1)); V = false; }
    uint32_t add(uint32_t a, uint32_t b, int bits, unsigned c = 0, bool keepZ = false);
    uint32_t sub(uint32_t a, uint32_t b, int bits, unsigned c = 0, bool keepZ = false);
    void jumpSub(uint32_t t) { push32(pc); pc = t & 0xffffff; }
    bool shift(uint16_t w); bool bitOp(uint16_t w, uint32_t addr, int reg); bool prefixed(uint16_t w);
};
}
