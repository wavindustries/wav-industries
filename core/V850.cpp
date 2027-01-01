#include "V850.h"
#include <algorithm>
namespace sp303 {
static int32_t sx(uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); }
V850::V850(const std::vector<uint8_t>& image, uint32_t loadAt, uint32_t ramAt, uint32_t ramBytes, uint32_t stack, uint32_t lo, uint32_t hi)
    : codeLo(lo), codeHi(hi), ramBase(ramAt), sp0(stack), ram(ramBytes, 0) { reset(); copyIn(loadAt, image); }
void V850::copyIn(uint32_t a, const std::vector<uint8_t>& b) { a -= ramBase; if (a < ram.size()) std::copy_n(b.begin(), std::min<size_t>(b.size(), ram.size() - a), ram.begin() + a); }
void V850::reset() { std::fill(ram.begin(), ram.end(), uint8_t(0)); std::fill(r, r + 32, 0u); r[3] = sp0; r[4] = kGp; r[5] = 0; paused = false; }
uint8_t V850::rd8(uint32_t a) const { const uint32_t o = a - ramBase; if (o < ram.size()) return ram[o]; if (a - romBase < romSize) return rom[a - romBase]; return ioRead ? uint8_t(ioRead(a, 1)) : 0; }
uint32_t V850::add(uint32_t a, uint32_t b) { const uint32_t v = a + b; CY = v < a; OV = (~(a ^ b) & (a ^ v)) >> 31; Z = !v; S = v >> 31; return v; }
uint32_t V850::sub(uint32_t a, uint32_t b) { const uint32_t v = a - b; CY = a < b; OV = ((a ^ b) & (a ^ v)) >> 31; Z = !v; S = v >> 31; return v; }
bool V850::cond(unsigned c) const {
    bool t = false;
    switch (c & 7) { case 0: t = OV; break; case 1: t = CY; break; case 2: t = Z; break; case 3: t = CY || Z; break;
        case 4: t = S; break; case 5: t = true; break; case 6: t = S != OV; break; case 7: t = (S != OV) || Z; break; }
    if ((c & 15) == 5) return true;
    if ((c & 15) == 13) return false;   // SA
    return (c & 8) ? !t : t;
}
bool V850::call(uint32_t a, uint32_t arg) { r[3] = sp0; r[6] = arg; r[31] = kExit; pc = a; return run(); }
bool V850::resume() { return paused ? run() : true; }
bool V850::run() {
    paused = false;
    for (int i = 0; i < 2000000; ++i) {
        if (pc == kExit) return true;
        if (!hooks.empty()) if (auto h = hooks.find(pc); h != hooks.end()) { h->second(*this); pc = r[31]; if (paused) return true; continue; }
        if (pc < codeLo || pc >= codeHi || !step()) return false;
        r[0] = 0; if (paused) return true;
    }
    return false;
}
bool V850::step() {
    const uint16_t h = rd16(pc); const unsigned op = h >> 5 & 63, r1 = h & 31, r2 = h >> 11; const uint32_t at = pc;
    const int32_t i5 = sx(r1, 5);
    const unsigned f4 = h >> 7 & 15;
    pc += 2;
    if (f4 == 11) { const int32_t d = sx(uint32_t(h >> 11) << 4 | uint32_t(h >> 4 & 7) << 1, 9); if (cond(h & 15)) pc = at + uint32_t(d); return true; }
    const uint32_t ep = r[30];
    switch (f4) {
    case 6: r[r2] = uint32_t(sx(rd8(ep + (h & 127)), 8)); return true;
    case 7: wr8(ep + (h & 127), uint8_t(r[r2])); return true;
    case 8: r[r2] = uint32_t(sx(rd16(ep + ((h & 127) << 1)), 16)); return true;
    case 9: wr16(ep + ((h & 127) << 1), uint16_t(r[r2])); return true;
    case 10: { const uint32_t a = ep + ((h & 126) << 1); if (h & 1) wr32(a, r[r2]); else r[r2] = rd32(a); return true; }
    default: break;
    }
    if (op < 0x18) switch (op) {
        case 0x00: if (r2) r[r2] = r[r1]; return true;
        case 0x01: r[r2] = ~r[r1]; logic(r[r2]); return true;
        case 0x02: if (!r2) { const uint32_t a = at + 2 + (r[r1] << 1); pc = at + 2 + uint32_t(sx(rd16(a), 16) * 2); return true; }
                   { const int32_t q = sx(r[r1], 16); if (!q) { OV = true; return true; } r[r2] = uint32_t(int32_t(r[r2]) / q); logic(r[r2]); return true; }
        case 0x03: if (!r2) { pc = r[r1] & ~1u; return true; } r[r2] = (h & 16) ? rd16(ep + ((h & 15) << 1)) : rd8(ep + (h & 15)); return true;
        case 0x04: if (!r2) { r[r1] &= 255; return true; } return false;
        case 0x05: if (!r2) { r[r1] = uint32_t(sx(r[r1], 8)); return true; } return false;
        case 0x06: if (!r2) { r[r1] &= 65535; return true; } return false;
        case 0x07: if (!r2) { r[r1] = uint32_t(sx(r[r1], 16)); return true; } r[r2] = uint32_t(sx(r[r2], 16) * sx(r[r1], 16)); return true;
        case 0x08: logic(r[r2] |= r[r1]); return true;
        case 0x09: logic(r[r2] ^= r[r1]); return true;
        case 0x0a: logic(r[r2] &= r[r1]); return true;
        case 0x0b: logic(r[r2] & r[r1]); return true;
        case 0x0c: r[r2] = sub(r[r1], r[r2]); return true;
        case 0x0d: r[r2] = sub(r[r2], r[r1]); return true;
        case 0x0e: r[r2] = add(r[r2], r[r1]); return true;
        case 0x0f: sub(r[r2], r[r1]); return true;
        case 0x10: if (!r2) return false; r[r2] = uint32_t(i5); return true;
        case 0x12: r[r2] = add(r[r2], uint32_t(i5)); return true;
        case 0x13: sub(r[r2], uint32_t(i5)); return true;
        case 0x14: CY = r1 && (r[r2] >> (r1 - 1) & 1); { const bool c = CY; logic(r[r2] >>= r1); CY = c; } return true;
        case 0x15: CY = r1 && (r[r2] >> (r1 - 1) & 1); { const bool c = CY; logic(r[r2] = uint32_t(int32_t(r[r2]) >> r1)); CY = c; } return true;
        case 0x16: CY = r1 && (r[r2] >> (32 - r1) & 1); { const bool c = CY; logic(r[r2] <<= r1); CY = c; } return true;
        case 0x17: r[r2] = uint32_t(sx(r[r2], 16) * i5); return true;
        default: return false;
    }
    const uint16_t w = rd16(pc); pc += 2; const int32_t d16 = int16_t(w);
    static const int8_t list[11] = {31, 29, 28, 23, 22, 21, 20, 27, 26, 25, 24};    // bits 5..15
    switch (op) {
    case 0x30: r[r2] = add(r[r1], uint32_t(d16)); return true;
    case 0x31: if (!r2) { r[r1] = w | uint32_t(rd16(pc)) << 16; pc += 2; return true; } r[r2] = r[r1] + uint32_t(d16); return true;
    case 0x32: case 0x33:
        if (!r2) {      // dispose
            uint32_t sp = r[3] + ((h >> 1 & 31) << 2);
            for (int b = 0; b < 11; ++b) if (w >> (b + 5) & 1) { r[list[b]] = rd32(sp); sp += 4; }
            if (h & 1) { r[30] = rd32(sp); sp += 4; }
            r[3] = sp; if (w & 31) pc = r[w & 31]; return true;
        }
        if (op == 0x33) return false;
        r[r2] = r[r1] + (uint32_t(w) << 16); return true;
    case 0x34: logic(r[r2] = r[r1] | w); return true;
    case 0x35: logic(r[r2] = r[r1] ^ w); return true;
    case 0x36: logic(r[r2] = r[r1] & w); return true;
    case 0x37: if (!r2) return false; r[r2] = uint32_t(sx(r[r1], 16) * d16); return true;
    case 0x38: r[r2] = uint32_t(sx(rd8(r[r1] + uint32_t(d16)), 8)); return true;
    case 0x39: { const uint32_t a = r[r1] + uint32_t(d16 & ~1); r[r2] = (w & 1) ? rd32(a) : uint32_t(sx(rd16(a), 16)); return true; }
    case 0x3a: wr8(r[r1] + uint32_t(d16), uint8_t(r[r2])); return true;
    case 0x3b: { const uint32_t a = r[r1] + uint32_t(d16 & ~1); if (w & 1) wr32(a, r[r2]); else wr16(a, uint16_t(r[r2])); return true; }
    case 0x3c: case 0x3d:
        if (!(w & 1)) { if (r2) r[r2] = at + 4; pc = at + uint32_t(sx(uint32_t(h & 63) << 16 | w, 22)); return true; }
        if (r2) { r[r2] = rd8(r[r1] + uint32_t((d16 & ~1) | (h >> 5 & 1))); return true; }
        if ((w & 31) != 1) return false;
        { uint32_t sp = r[3];     // prepare: mirror of dispose
          if (h & 1) { sp -= 4; wr32(sp, r[30]); }
          for (int b = 10; b >= 0; --b) if (w >> (b + 5) & 1) { sp -= 4; wr32(sp, r[list[b]]); }
          r[3] = sp - ((h >> 1 & 31) << 2); return true; }
    case 0x3e: { const uint32_t a = r[r1] + uint32_t(d16); const uint8_t m = uint8_t(1 << (h >> 11 & 7)), v = rd8(a); Z = !(v & m);
        switch (h >> 14) { case 0: wr8(a, v | m); break; case 1: wr8(a, v ^ m); break; case 2: wr8(a, uint8_t(v & ~m)); break; default: break; } return true; }
    case 0x3f: {
        if (w & 1) { r[r2] = rd16(r[r1] + uint32_t(d16 & ~1)); return true; }
        const unsigned r3 = w >> 11, x = w & 0x7ff;
        if (x == 0x160) return true;            // di / ei
        if (x == 0x040) { if (r1 != 5) return false; r[r2] = uint32_t(Z) | uint32_t(S) << 1 | uint32_t(OV) << 2 | uint32_t(CY) << 3; return true; }     // stsr psw
        if (x == 0x020) { if (r2 != 5) return false; const uint32_t v = r[r1]; Z = v & 1; S = v & 2; OV = v & 4; CY = v & 8; return true; }           // ldsr psw
        if (x == 0x000) { r[r2] = cond(r1 & 15); return true; }
        if (x == 0x080 || x == 0x0a0 || x == 0x0c0) { const unsigned n = r[r1] & 31; uint32_t v = r[r2];
            v = x == 0x080 ? v >> n : x == 0x0a0 ? uint32_t(int32_t(v) >> n) : v << n; r[r2] = v; logic(v); return true; }
        if (x == 0x220 || x == 0x222) { const uint64_t p = x == 0x220 ? uint64_t(int64_t(int32_t(r[r1])) * int32_t(r[r2])) : uint64_t(r[r1]) * r[r2]; r[r2] = uint32_t(p); r[r3] = uint32_t(p >> 32); return true; }
        if ((x & 0x7c3) == 0x240) { const int32_t im = sx((x >> 2 & 15) << 5 | r1, 9); const int64_t p = int64_t(int32_t(r[r2])) * im; r[r2] = uint32_t(p); r[r3] = uint32_t(uint64_t(p) >> 32); return true; }
        if ((x & 0x7c3) == 0x242) { const uint32_t im = (x >> 2 & 15) << 5 | r1; const uint64_t p = uint64_t(r[r2]) * im; r[r2] = uint32_t(p); r[r3] = uint32_t(p >> 32); return true; }
        if (x == 0x280 || x == 0x282 || x == 0x2c0 || x == 0x2c2) {
            const int32_t dv = x < 0x2c0 ? sx(r[r1], 16) : int32_t(r[r1]); if (!dv) { OV = true; return true; }
            uint32_t q, m;
            if (x & 2) { const uint32_t u = x < 0x2c0 ? r[r1] & 0xffff : r[r1]; if (!u) return true; q = r[r2] / u; m = r[r2] % u; }
            else { const int64_t n = int32_t(r[r2]); q = uint32_t(n / dv); m = uint32_t(n % dv); }
            r[r2] = q; r[r3] = m; logic(q); return true; }
        if ((x & 0x7e1) == 0x300) { r[r3] = cond(x >> 1 & 15) ? uint32_t(i5) : r[r2]; return true; }
        if ((x & 0x7e1) == 0x320) { r[r3] = cond(x >> 1 & 15) ? r[r1] : r[r2]; return true; }
        return false; }
    default: return false;
    }
}
}
