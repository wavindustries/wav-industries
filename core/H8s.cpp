#include "H8s.h"
#include <algorithm>
namespace sp808 {
static uint32_t abs16(uint16_t a) { return a & 0x8000 ? 0xff0000u | a : a; }
static uint32_t mask(int b) { return b == 32 ? ~0u : (1u << b) - 1; }
void H8s::reset() { std::fill(ram.begin(), ram.end(), uint8_t(0)); std::fill(er, er + 8, 0u); er[7] = kStack; }
uint8_t H8s::rd8(uint32_t a) const {
    a &= 0xffffff;
    if (a - kRam < kRamSize) return ram[a - kRam];
    if (a - kRom < rom.size()) return rom[a - kRom];
    return ioRead ? ioRead(a) : 0;
}
void H8s::wr8(uint32_t a, uint8_t v) { a &= 0xffffff; if (a - kRam < kRamSize) ram[a - kRam] = v; else if (a - kRom >= rom.size() && ioWrite) ioWrite(a, v); }
bool H8s::cond(unsigned c) const {
    bool t = true;
    switch (c >> 1) { case 0: t = true; break; case 1: t = !(C || Z); break; case 2: t = !C; break; case 3: t = !Z; break;
        case 4: t = !V; break; case 5: t = !N; break; case 6: t = N == V; break; default: t = !Z && N == V; }
    return c & 1 ? !t : t;
}
uint32_t H8s::add(uint32_t a, uint32_t b, int n, unsigned c, bool keepZ) {
    const uint32_t m = mask(n); a &= m; b &= m; const uint64_t s = uint64_t(a) + b + c; const uint32_t v = uint32_t(s) & m;
    C = s >> n & 1; V = (~(a ^ b) & (a ^ v)) >> (n - 1) & 1; N = v >> (n - 1) & 1; H = ((a ^ b ^ v) >> (n - 4)) & 1; Z = keepZ ? (Z && !v) : !v; return v;
}
uint32_t H8s::sub(uint32_t a, uint32_t b, int n, unsigned c, bool keepZ) {
    const uint32_t m = mask(n); a &= m; b &= m; const uint64_t s = uint64_t(a) - b - c; const uint32_t v = uint32_t(s) & m;
    C = s >> n & 1; V = ((a ^ b) & (a ^ v)) >> (n - 1) & 1; N = v >> (n - 1) & 1; H = ((a ^ b ^ v) >> (n - 4)) & 1; Z = keepZ ? (Z && !v) : !v; return v;
}
bool H8s::call(uint32_t a, int budget) {
    push32(kExit); pc = a;
    while (budget-- > 0) {
        if (pc == kExit) return true;
        if (auto h = hooks.find(pc); h != hooks.end()) { h->second(*this); pc = rd32(er[7]) & 0xffffff; er[7] += 4; continue; }
        if (pc - kRom >= rom.size() || !step()) return false;
    }
    return false;
}
bool H8s::shift(uint16_t w) {
    const unsigned hi = w >> 8, k = w >> 4 & 15, r = w & 15; const int sz = (k & 3) == 0 ? 8 : (k & 3) == 1 ? 16 : 32; const bool two = (k & 7) == 7 || ((k & 4) && (k & 3) < 2);
    // sizes: 0/1/3 by one, 4/5/7 by two; +8 selects the arithmetic or rotate form
    const bool alt = k & 8; uint32_t v = sz == 8 ? r8(r) : sz == 16 ? r16(r) : er[r & 7]; const uint32_t m = mask(sz), top = 1u << (sz - 1);
    if ((k & 3) == 2) return false;
    bool ov = false;
    for (int i = 0; i < (two ? 2 : 1); ++i) switch (hi) {
        case 0x10: C = v & top; if (alt && (((v << 1) ^ v) & top)) ov = true; v = v << 1 & m; break;
        case 0x11: C = v & 1; v = alt ? (v >> 1 | (v & top)) : v >> 1; break;
        case 0x12: { const bool o = v & top; v = (v << 1 | (alt ? o : C)) & m; C = o; break; }
        default:   { const bool o = v & 1; v = v >> 1 | ((alt ? o : C) ? top : 0); C = o; break; }
    }
    if (sz == 8) s8(r, uint8_t(v)); else if (sz == 16) s16(r, uint16_t(v)); else er[r & 7] = v;
    mov(v, sz); V = ov; return true;
}
bool H8s::bitOp(uint16_t w, uint32_t a, int reg) {
    const unsigned op = w >> 8; const uint8_t v = reg >= 0 ? r8(unsigned(reg)) : rd8(a); const unsigned n = op < 0x67 ? r8(w >> 4 & 15) & 7 : w >> 4 & 7; const uint8_t m = uint8_t(1u << n); const bool inv = w & 0x80, b = v & m;
    auto put = [&](uint8_t x) { if (reg >= 0) s8(unsigned(reg), x); else wr8(a, x); };
    switch (op) {
    case 0x60: case 0x70: put(v | m); break;
    case 0x61: case 0x71: put(v ^ m); break;
    case 0x62: case 0x72: put(uint8_t(v & ~m)); break;
    case 0x63: case 0x73: Z = !b; break;
    case 0x67: put(uint8_t((v & ~m) | ((C != inv) ? m : 0))); break;
    case 0x74: C = C || (b != inv); break; case 0x75: C = C != (b != inv); break; case 0x76: C = C && (b != inv); break; case 0x77: C = b != inv; break;
    default: return false; }
    return true;
}
bool H8s::prefixed(uint16_t w) {
    if (w == 0x0100) {          // mov.l
        const uint16_t o = fetch(); const unsigned s = o >> 4 & 7, d = o & 7; const bool st = o & 0x80; uint32_t a;
        switch (o >> 8) {
        case 0x69: a = er[s]; break;
        case 0x6f: a = er[s] + uint32_t(int32_t(int16_t(fetch()))); break;
        case 0x6d: if (st) { er[s] -= 4; const uint32_t v = er[d]; wr32(er[s], v); mov(v, 32); } else { const uint32_t v = rd32(er[s]); er[s] += 4; er[d] = v; mov(v, 32); } return true;
        case 0x6b: if ((o & 0x70) == 0) a = abs16(fetch()); else if ((o & 0x70) == 0x20) a = fetch32(); else return false; break;
        case 0x78: { const uint16_t p = fetch(); a = er[s] + fetch32(); if ((p & 0xff70) != 0x6b20) return false; if (p & 0x80) { wr32(a, er[p & 7]); mov(er[p & 7], 32); } else { er[p & 7] = rd32(a); mov(er[p & 7], 32); } return true; }
        default: return false; }
        if (st) wr32(a, er[d]); else er[d] = rd32(a);
        mov(er[d], 32); return true;
    }
    if ((w & 0xffcf) == 0x0100) {       // ldm / stm
        const int n = (w >> 4 & 3) + 1; const uint16_t o = fetch(); const unsigned r = o & 7;
        if ((o & 0xfff8) == 0x6df0) { for (int i = 0; i < n; ++i) push32(er[(r + unsigned(i)) & 7]); return true; }
        if ((o & 0xfff8) == 0x6d70) { for (int i = 0; i < n; ++i) { er[(r - unsigned(i)) & 7] = rd32(er[7]); er[7] += 4; } return true; }
        return false;
    }
    const uint16_t o = fetch(); const unsigned s = o >> 4 & 15, d = o & 15;
    if (w == 0x01f0) { switch (o >> 8) { case 0x64: er[d & 7] |= er[s & 7]; break; case 0x65: er[d & 7] ^= er[s & 7]; break; case 0x66: er[d & 7] &= er[s & 7]; break; default: return false; } mov(er[d & 7], 32); return true; }
    if (w == 0x01c0) {
        if (o >> 8 == 0x50) { const int v = int8_t(r8(s)) * int8_t(r16(d)); s16(d, uint16_t(v)); N = v < 0; Z = !v; return true; }
        if (o >> 8 == 0x52) { const int32_t v = int32_t(int16_t(r16(s))) * int16_t(er[d & 7]); er[d & 7] = uint32_t(v); N = v < 0; Z = !v; return true; }
    }
    if (w == 0x01d0) {
        if (o >> 8 == 0x51) { const int b = int8_t(r8(s)), a = int16_t(r16(d)); Z = !b; if (b) { const int q = a / b; N = q < 0; s16(d, uint16_t((a % b & 255) << 8 | (q & 255))); } return true; }
        if (o >> 8 == 0x53) { const int64_t b = int16_t(r16(s)), a = int32_t(er[d & 7]); Z = !b; if (b) { const int64_t q = a / b; N = q < 0; er[d & 7] = uint32_t((a % b & 0xffff) << 16 | (q & 0xffff)); } return true; }
    }
    return false;
}
bool H8s::step() {
    at = pc; const uint16_t w = fetch(); const unsigned op = w >> 8, s = w >> 4 & 15, d = w & 15; const uint8_t i8 = uint8_t(w);
    if (op >= 0x80) { const unsigned r = op & 15;
        switch (op >> 4) { case 8: s8(r, uint8_t(add(r8(r), i8, 8))); return true; case 9: s8(r, uint8_t(add(r8(r), i8, 8, C, true))); return true;
            case 10: sub(r8(r), i8, 8); return true; case 11: s8(r, uint8_t(sub(r8(r), i8, 8, C, true))); return true;
            case 12: s8(r, r8(r) | i8); break; case 13: s8(r, r8(r) ^ i8); break; case 14: s8(r, r8(r) & i8); break; default: s8(r, i8); }
        mov(r8(r), 8); return true; }
    if (op >= 0x40 && op < 0x50) { if (cond(op & 15)) pc += uint32_t(int32_t(int8_t(i8))); return true; }
    if (op >= 0x20 && op < 0x40) { const uint32_t a = 0xffff00u | i8; const unsigned r = op & 15; if (op < 0x30) s8(r, rd8(a)); else wr8(a, r8(r)); mov(r8(r), 8); return true; }
    switch (op) {
    case 0x00: return w == 0;
    case 0x01: return prefixed(w);
    case 0x02: s8(d, uint8_t(C | V << 1 | Z << 2 | N << 3 | H << 5 | 0x80)); return true;
    case 0x03: { const uint8_t v = r8(d); C = v & 1; V = v >> 1 & 1; Z = v >> 2 & 1; N = v >> 3 & 1; H = v >> 5 & 1; return true; }
    case 0x04: case 0x05: case 0x06: case 0x07: { uint8_t v = uint8_t(C | V << 1 | Z << 2 | N << 3 | H << 5); v = op == 4 ? v | i8 : op == 5 ? v ^ i8 : op == 6 ? v & i8 : i8; C = v & 1; V = v >> 1 & 1; Z = v >> 2 & 1; N = v >> 3 & 1; H = v >> 5 & 1; return true; }
    case 0x08: s8(d, uint8_t(add(r8(d), r8(s), 8))); return true;
    case 0x09: s16(d, uint16_t(add(r16(d), r16(s), 16))); return true;
    case 0x0a: if (s & 8) { er[d & 7] = add(er[d & 7], er[s & 7], 32); return true; } if (s) return false; { const uint8_t v = uint8_t(r8(d) + 1); V = v == 0x80; N = v >> 7; Z = !v; s8(d, v); return true; }
    case 0x0b: switch (s) { case 0: er[d & 7] += 1; return true; case 8: er[d & 7] += 2; return true; case 9: er[d & 7] += 4; return true;
            case 5: case 13: { const int k = s == 5 ? 1 : 2; const uint16_t o = r16(d), v = uint16_t(o + k); V = !(o & 0x8000) && (v & 0x8000); N = v >> 15; Z = !v; s16(d, v); return true; }
            case 7: case 15: { const uint32_t k = s == 7 ? 1 : 2, o = er[d & 7], v = o + k; V = !(o >> 31) && v >> 31; N = v >> 31; Z = !v; er[d & 7] = v; return true; } default: return false; }
    case 0x0c: s8(d, r8(s)); mov(r8(d), 8); return true;
    case 0x0d: s16(d, r16(s)); mov(r16(d), 16); return true;
    case 0x0e: s8(d, uint8_t(add(r8(d), r8(s), 8, C, true))); return true;
    case 0x0f: if (!(s & 8)) return false; er[d & 7] = er[s & 7]; mov(er[d & 7], 32); return true;
    case 0x10: case 0x11: case 0x12: case 0x13: return shift(w);
    case 0x14: s8(d, r8(d) | r8(s)); mov(r8(d), 8); return true;
    case 0x15: s8(d, r8(d) ^ r8(s)); mov(r8(d), 8); return true;
    case 0x16: s8(d, r8(d) & r8(s)); mov(r8(d), 8); return true;
    case 0x17: switch (s) { case 0: s8(d, uint8_t(~r8(d))); mov(r8(d), 8); return true; case 1: s16(d, uint16_t(~r16(d))); mov(r16(d), 16); return true; case 3: er[d & 7] = ~er[d & 7]; mov(er[d & 7], 32); return true;
            case 5: s16(d, r16(d) & 255); mov(r16(d), 16); return true; case 7: er[d & 7] &= 0xffff; mov(er[d & 7], 32); return true;
            case 8: s8(d, uint8_t(sub(0, r8(d), 8))); return true; case 9: s16(d, uint16_t(sub(0, r16(d), 16))); return true; case 11: er[d & 7] = sub(0, er[d & 7], 32); return true;
            case 13: s16(d, uint16_t(int16_t(int8_t(r16(d))))); mov(r16(d), 16); return true; case 15: er[d & 7] = uint32_t(int32_t(int16_t(er[d & 7]))); mov(er[d & 7], 32); return true; default: return false; }
    case 0x18: s8(d, uint8_t(sub(r8(d), r8(s), 8))); return true;
    case 0x19: s16(d, uint16_t(sub(r16(d), r16(s), 16))); return true;
    case 0x1a: if (s & 8) { er[d & 7] = sub(er[d & 7], er[s & 7], 32); return true; } if (s) return false; { const uint8_t o = r8(d), v = uint8_t(o - 1); V = o == 0x80; N = v >> 7; Z = !v; s8(d, v); return true; }
    case 0x1b: switch (s) { case 0: er[d & 7] -= 1; return true; case 8: er[d & 7] -= 2; return true; case 9: er[d & 7] -= 4; return true;
            case 5: case 13: { const int k = s == 5 ? 1 : 2; const uint16_t o = r16(d), v = uint16_t(o - k); V = (o & 0x8000) && !(v & 0x8000); N = v >> 15; Z = !v; s16(d, v); return true; }
            case 7: case 15: { const uint32_t k = s == 7 ? 1 : 2, o = er[d & 7], v = o - k; V = o >> 31 && !(v >> 31); N = v >> 31; Z = !v; er[d & 7] = v; return true; } default: return false; }
    case 0x1c: sub(r8(d), r8(s), 8); return true;
    case 0x1d: sub(r16(d), r16(s), 16); return true;
    case 0x1e: s8(d, uint8_t(sub(r8(d), r8(s), 8, C, true))); return true;
    case 0x1f: if (!(s & 8)) return false; sub(er[d & 7], er[s & 7], 32); return true;
    case 0x50: s16(d, uint16_t(r8(s) * (r16(d) & 255))); return true;
    case 0x51: { const unsigned b = r8(s), a = r16(d); Z = !b; N = b >> 7; if (b) s16(d, uint16_t((a % b) << 8 | (a / b & 255))); return true; }
    case 0x52: er[d & 7] = uint32_t(r16(s)) * (er[d & 7] & 0xffff); return true;
    case 0x53: { const uint32_t b = r16(s), a = er[d & 7]; Z = !b; N = b >> 15; if (b) er[d & 7] = (a % b) << 16 | (a / b & 0xffff); return true; }
    case 0x54: if (w != 0x5470) return false; pc = rd32(er[7]) & 0xffffff; er[7] += 4; return true;
    case 0x55: jumpSub(pc + uint32_t(int32_t(int8_t(i8)))); return true;
    case 0x58: { const int16_t o = int16_t(fetch()); if (cond(s)) pc += uint32_t(int32_t(o)); return true; }
    case 0x59: pc = er[s & 7] & 0xffffff; return true;
    case 0x5a: pc = uint32_t(i8) << 16 | fetch(); return true;
    case 0x5c: { const int16_t o = int16_t(fetch()); jumpSub(pc + uint32_t(int32_t(o))); return true; }
    case 0x5d: jumpSub(er[s & 7]); return true;
    case 0x5e: { const uint32_t t = uint32_t(i8) << 16 | fetch(); jumpSub(t); return true; }
    case 0x64: s16(d, r16(d) | r16(s)); mov(r16(d), 16); return true;
    case 0x65: s16(d, r16(d) ^ r16(s)); mov(r16(d), 16); return true;
    case 0x66: s16(d, r16(d) & r16(s)); mov(r16(d), 16); return true;
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x67: case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77: return bitOp(w, 0, int(d));
    case 0x68: case 0x69: case 0x6c: case 0x6d: case 0x6e: case 0x6f: {
        const bool word = op & 1, st = s & 8; const unsigned b = s & 7; uint32_t a = er[b]; const uint32_t n = word ? 2 : 1;
        if (op >= 0x6e) a += uint32_t(int32_t(int16_t(fetch())));
        else if (op >= 0x6c && st) { er[b] -= n; a = er[b]; }
        if (word) { if (st) { const uint16_t v = r16(d); wr16(a, v); mov(v, 16); } else { const uint16_t v = rd16(a); if (op == 0x6d) er[b] += 2; s16(d, v); mov(v, 16); } }
        else      { if (st) { const uint8_t v = r8(d); wr8(a, v); mov(v, 8); } else { const uint8_t v = rd8(a); if (op == 0x6c) er[b] += 1; s8(d, v); mov(v, 8); } }
        return true; }
    case 0x6a: case 0x6b: {
        const bool word = op & 1;
        if (!word && (i8 == 0x10 || i8 == 0x18 || i8 == 0x30 || i8 == 0x38)) { const uint32_t a = i8 & 0x20 ? fetch32() : abs16(fetch()); return bitOp(fetch(), a, -1); }
        const unsigned k = s & 7; if (k != 0 && k != 2) return false;
        const uint32_t a = k ? fetch32() : abs16(fetch()); const bool st = s & 8;
        if (word) { if (st) wr16(a, r16(d)); else s16(d, rd16(a)); mov(r16(d), 16); } else { if (st) wr8(a, r8(d)); else s8(d, rd8(a)); mov(r8(d), 8); }
        return true; }
    case 0x78: { const uint16_t o = fetch(); const uint32_t a = er[s & 7] + fetch32(); const unsigned r = o & 15; const bool st = o & 0x80;
        if ((o & 0xff70) == 0x6a20) { if (st) wr8(a, r8(r)); else s8(r, rd8(a)); mov(r8(r), 8); return true; }
        if ((o & 0xff70) == 0x6b20) { if (st) wr16(a, r16(r)); else s16(r, rd16(a)); mov(r16(r), 16); return true; }
        return false; }
    case 0x79: { const uint16_t v = fetch(); switch (s) { case 0: s16(d, v); break; case 1: s16(d, uint16_t(add(r16(d), v, 16))); return true; case 2: sub(r16(d), v, 16); return true; case 3: s16(d, uint16_t(sub(r16(d), v, 16))); return true;
            case 4: s16(d, r16(d) | v); break; case 5: s16(d, r16(d) ^ v); break; case 6: s16(d, r16(d) & v); break; default: return false; } mov(r16(d), 16); return true; }
    case 0x7a: { const uint32_t v = fetch32(); uint32_t& e = er[d & 7]; switch (s) { case 0: e = v; break; case 1: e = add(e, v, 32); return true; case 2: sub(e, v, 32); return true; case 3: e = sub(e, v, 32); return true;
            case 4: e |= v; break; case 5: e ^= v; break; case 6: e &= v; break; default: return false; } mov(e, 32); return true; }
    case 0x7c: case 0x7d: return bitOp(fetch(), er[s & 7], -1);
    case 0x7e: case 0x7f: return bitOp(fetch(), 0xffff00u | i8, -1);
    default: return false; }
}
}
