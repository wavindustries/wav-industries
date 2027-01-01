#include "Esp2.h"
#include <algorithm>
#include <cstring>
namespace sp808 {
namespace {
inline int32_t sx(uint32_t v, int b) { return int32_t(v << (32 - b)) >> (32 - b); }
inline int32_t sat24(int32_t v) { return v > 0x7fffff ? 0x7fffff : v < -0x800000 ? -0x800000 : v; }
inline uint16_t pack(int32_t v) { for (unsigned e = 0; e < 4; ++e) { const int32_t m = v >> (4 + 2 * e); if (m >= -8192 && m <= 8191) return uint16_t((m & 0x3fff) | e << 14); } return 0; }
inline int32_t unpack(uint16_t u) { return (int32_t(u & 0x1fff) - int32_t(u & 0x2000)) * (1 << (4 + 2 * (u >> 14))); }
constexpr uint8_t kShift[4] = {7, 6, 5, 3};
}
void Esp2::reset() { std::memset(prog, 0, sizeof prog); used = 0; for (uint32_t i = 0; i < 0x400; ++i) decode(i); std::memset(cfg, 0, sizeof cfg); clearMemory(); }
void Esp2::clearMemory() {
    std::fill(eram.begin(), eram.end(), uint16_t(0)); std::memset(iram, 0, sizeof iram); std::memset(gram, 0, sizeof gram); std::memset(R, 0, sizeof R);
    A = B = Acc(); next = cur = Tx(); skipPos = skipNeg = 0; cmpReady = cmpValue = 0; cmpPending = cmpNeg = false; last = ewl = erl = vofs = 0; lastMul = false; high = false; fade = 0; hasFade = false;
}
void Esp2::setWord(uint32_t i, uint32_t w) { i &= 0x3ff; w &= 0xfffffff; if (prog[i] != w) { prog[i] = w; decode(i); if (w && i >= used) used = i + 1; else if (!w && i + 1 == used) while (used && !prog[used - 1]) --used; } }
void Esp2::decode(uint32_t n) {
    const uint32_t w = prog[n]; Ins& i = ins[n]; i.w = w; i.op = uint8_t(w >> 16 & 0x7c); i.mem = uint8_t(w >> 10); i.sh = kShift[w >> 8 & 3]; i.c = int8_t(w); i.field = uint8_t(w >> 23 & 31);
    i.target = uint16_t(w & 0x3ff); i.sub = i.mem & 15; i.nop = w == 0; i.hasK = i.mem >= 1 && i.mem <= 4; i.k = i.hasK ? 0x10 << (6 * (i.mem - 1)) : 0;
    i.toB = i.rep = i.fromB = i.ctl = false; i.coefWrite = 0xff; const bool s0 = w >> 8 & 1, s1 = w >> 9 & 1;
    switch (i.op) {
    case 0x04: i.rep = true; break;
    case 0x10: i.toB = true; break;
    case 0x14: i.toB = i.rep = true; break;
    case 0x08: i.rep = true; break;
    case 0x0c: i.rep = i.fromB = true; break;
    case 0x18: i.toB = i.rep = true; break;
    case 0x1c: i.toB = i.rep = i.fromB = true; break;
    case 0x5c: i.toB = i.fromB = true; break;
    case 0x20: case 0x24: i.toB = s1; i.rep = i.op == 0x24; i.sh = s0 ? 6 : 7; break;
    case 0x28: case 0x2c: i.toB = s1; i.rep = true; i.fromB = i.op == 0x2c; break;
    case 0x3c: i.fromB = true; break;
    case 0x30: i.toB = i.c & 2; i.rep = !(i.c & 1); break;
    case 0x34: i.ctl = i.mem >= 0xb0 || (i.mem & 0xcf) == 0x45; if (i.mem >= 0xb0 && i.mem < 0xc0) i.sub = 16;      // coefficient load that also reports its end stops to the host
        else if (i.ctl) { i.toB = i.mem & 0x20; i.rep = i.mem & 0x10; }
        if ((i.mem & 0xe0) == 0xa0) { const unsigned r = i.mem >> 1 & 7; i.fromB = i.mem & 1; if (r < 3 || r >= 6) i.coefWrite = uint8_t(r); } break;
    case 0x44: case 0x4c: case 0x50: case 0x64: case 0x6c: case 0x74: case 0x7c: i.rep = true; break;
    default: break; }
    const bool mac = i.op == 0 || i.op == 0x04 || i.op == 0x10 || i.op == 0x14, store = i.op == 0x08 || i.op == 0x0c || i.op == 0x18 || i.op == 0x1c || i.op == 0x58 || i.op == 0x5c;
    i.simple = i.nop || mac ? 1 : store ? 2 : 0;
}
void Esp2::hostWrite(uint32_t a, uint8_t v) {
    a &= 0x3fff;
    if (a >= 0x2000) { if (a < 0x2008) cfg[a & 7] = v; return; }
    stage[a & 3] = v; if ((a & 3) != 3) return;
    const uint32_t n = a >> 2 & 0x3ff; const bool core1 = a & 0x1000;
    if ((cfg[3] & 3) == 3) { latch = core1 ? prog[n] : other[n]; return; }
    if (!core1) { if (!(cfg[3] & 3)) other[n] = (uint32_t(stage[0]) | uint32_t(stage[1]) << 8 | uint32_t(stage[2]) << 16 | uint32_t(stage[3]) << 24) & 0xfffffff; return; }      // the mixer core is only remembered, not run
    const uint8_t* b = stage; auto adv = [n](uint32_t k) { return std::min(n + k, kWords - 1); };
    switch (cfg[3] & 3) {
    case 0: setWord(n, uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24); break;
    case 1: setWord(n, (prog[n] & ~0x3ffu) | b[0] | (b[1] & 3u) << 8); setWord(adv(1), (prog[adv(1)] & ~0x3ffu) | uint32_t(b[1] >> 2) | (b[2] & 15u) << 6); break;
    case 2: { const uint32_t f[5] = {uint32_t(b[0] >> 3), b[1] & 31u, uint32_t(b[1] >> 5) | (b[2] & 3u) << 3, b[2] >> 2 & 31u, uint32_t(b[2] >> 7) | (b[3] & 15u) << 1};
        for (uint32_t k = 0; k < 5; ++k) setWord(adv(k), (prog[adv(k)] & ~(31u << 23)) | f[k] << 23);
        break; }
    default: break; }
}
int32_t Esp2::coefficient(unsigned n, unsigned tr) const {
    int32_t v = n == 6 ? int32_t(uint32_t(vofs) << 11 & 0x7fffff) : R[n == 7 ? 5 : n];
    if (tr == 8) v = ~v; else if (tr == 16) v = v >= 0 ? (~v & 0x7fffff) : ~(v & 0x7fffff);
    return v;
}
// Delay memory controller: a transfer starts on a word with mode bits, collects a
// 20-bit address from the next four and completes seven slots after it began.
void Esp2::memory(int c, uint8_t f) {
    const bool accept = c < 755 && c >= nextCmd; int st = c - next.start;
    if (accept && !next.on && (f & 0x18)) { next = Tx(); next.on = true; next.mode = f; next.start = c; nextCmd = c + 5; st = 0; }
    else if (next.on && st >= 1 && st <= 4) { const int k = (st - 1) * 5; next.imm += uint32_t(f) << k; next.var |= uint32_t(vofs) >> 12 & (0x1fu << k) & 0x3ffff; }
    if (cur.on && c == cur.start + 7) {
        if ((cur.mode & 0x18) == 0x10) {
            uint16_t& m = eram[cur.addr & (kEram - 1)]; const uint16_t hi = pack(ewl) & 0xff00; m = uint16_t(hi | (cur.isShort ? (m & 0xff) : (cur.packed & 0xff))); erl = unpack(m);
        } else { const uint16_t m = eram[cur.addr & (kEram - 1)]; erl = unpack(cur.isShort ? uint16_t((m & 0xff00) | m >> 8) : m); }
        cur.on = false;
    }
    if (next.on && st == 5) {
        cur = next; next.on = false; cur.packed = pack(ewl); cur.addr = epos + (cur.imm & 0x3ffff);
        if ((cur.mode & 0x18) == 0x18) { uint32_t m = 0; for (int b = 0; b < 20; b += 5) if (cur.imm >> b & 1) m |= 0x1fu << b; cur.addr = (epos & ~m) + cur.var + (cur.imm >> 1 & 1); high = cur.imm & 0x100; }
        if (high) cur.addr += 0x40000;
        if (accept && (f & 0x18)) { next = Tx(); next.on = next.isShort = true; next.mode = f; next.start = c; nextCmd = c + 5; }
    }
}
void Esp2::process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR) {
    gat(port[0]) = sat24(inL); gat(port[1]) = sat24(inR);
    uint32_t pc = 0; int32_t jumpAt = -1; uint32_t jumpTo = 0; nextCmd = 0; next.on = cur.on = false;
    for (int c = 0; c < int(kActive); ++c) {
        // Past the last instruction everything in flight settles within a few slots; skip the idle rest of the frame.
        if (pc >= used + 16 && jumpAt < 0) { hp = (hp + (kActive - unsigned(c))) % 3; break; }
        const uint8_t field = pc < kWords ? ins[pc].field : 0;
        if (int32_t(pc) == jumpAt) { pc = jumpTo; jumpAt = -1; }
        if (pc >= 0x400) break;
        const Ins& i = ins[pc++];
        if (!(next.on | cur.on) && !(field & 0x18) && !(skipPos | skipNeg | cmpReady) && !cmpPending && i.simple) {
            // plain multiply-accumulate, optionally storing first
            if (i.nop) lastMul = false;
            else {
                int32_t m; if (i.simple == 2) m = at(i.mem) = sat24(i.fromB ? B.h[hp] : A.h[hp]); else m = i.hasK ? i.k : at(i.mem);
                Acc& d = i.toB ? B : A; d.v = sx((i.rep ? 0u : uint32_t(d.v)) + uint32_t((m * i.c) >> i.sh), 30); last = m; lastMul = false;
            }
            A.h[hp] = A.v; B.h[hp] = B.v; if (++hp == 3) hp = 0;
            continue;
        }
        const int32_t pA = A.h[hp], pB = B.h[hp], from = i.fromB ? pB : pA;
        if (i.coefWrite != 0xff) R[i.coefWrite] = sat24(from);
        if (next.on || cur.on || (field & 0x18)) memory(c, field);
        bool cmp = false;
        if (!i.nop) {
            int32_t m = i.hasK ? i.k : at(i.mem), k = i.c; bool isMul = false;
            switch (i.op) {
            case 0x08: case 0x0c: case 0x18: case 0x1c: case 0x58: case 0x5c: m = at(i.mem) = sat24(from); break;
            case 0x20: case 0x24: m = gat(i.mem); break;
            case 0x28: case 0x2c: gat(i.mem) = sat24(from); break;
            case 0x38: case 0x3c: m = gat(i.mem) = sat24(from); break;
            case 0x30: { const unsigned f = uint8_t(i.c); if (f & 4) { m = sat24(i.toB ? pB : pA); if ((f & 0x1c) == 0x1c) m = m >= 0 ? 0x7fffff : -0x800000; at(i.mem) = m; }
                lastTr = f & 0x18; k = coefficient(f >> 5, lastTr) >> 16; isMul = true; break; }
            case 0x34: if (i.ctl) { const int32_t v = i.toB ? pB : pA; switch (i.sub) {
                    case 0: if (v == 0) { jumpTo = i.target; jumpAt = int32_t(pc) + 2; } break;
                    case 1: if (v < 0)  { jumpTo = i.target; jumpAt = int32_t(pc) + 2; } break;
                    case 2: if (v >= 0) { jumpTo = i.target; jumpAt = int32_t(pc) + 2; } break;
                    case 3: jumpTo = i.target; jumpAt = int32_t(pc) + 2; break;
                    case 6: m = last >> 7; if (lastMul) k = coefficient(uint8_t(i.c) >> 5, lastTr) >> 9 & 0x7f; break;
                    case 7: vofs = v; break;
                    case 16: hasFade = true; fade = pA <= 0 ? 1 : pA >= 0x7fffff ? 2 : 0; break;      // status nibble the host polls
                    case 11: ewl = sat24(v); break;
                    case 12: case 13: case 14: case 15: m = at(i.mem | 0xf0) = erl; break;
                    default: break; } } break;
            case 0x40: case 0x44: m = at(i.mem) = sx(uint32_t(pA), 24); break;
            case 0x48: case 0x4c: m = at(i.mem) = std::max(0, sat24(pA)); break;
            case 0x50: cmp = true; break;
            case 0x60: case 0x64: case 0x70: case 0x74: m = ~m & 0x7fffff; break;
            case 0x68: case 0x6c: m = at(i.mem) = sat24(pA); m = (m >= 0 ? ~m : m) & 0x7fffff; break;
            case 0x78: case 0x7c: m = at(i.mem) = sat24(pA); m = (m < 0 ? ~m : m) & 0x7fffff; break;
            default: break; }
            if ((cmpNeg ? skipNeg : skipPos) & 1) m = 0;
            Acc& d = i.toB ? B : A; const uint32_t sum = (i.rep ? 0u : uint32_t(d.v)) + uint32_t((m * k) >> i.sh); d.v = sx(sum, 30);
            last = m; lastMul = isMul;
        } else lastMul = false;
        // Compare: the sign of A one slot later blanks operands at +5,+6 (positive) or +7..+10 (negative).
        if (cmp || cmpPending || skipPos || skipNeg || cmpReady) {
            skipPos >>= 1; skipNeg >>= 1; if (cmpReady & 1) cmpNeg = cmpValue & 1; cmpReady >>= 1; cmpValue >>= 1;
            if (cmpPending) { cmpReady |= 4; if (A.v < 0) cmpValue |= 4; skipPos |= 0x18; skipNeg |= 0x1e0; }
            cmpPending = cmp;
        }
        A.h[hp] = A.v; B.h[hp] = B.v; if (++hp == 3) hp = 0;
    }
    outL = at(port[2]); outR = at(port[3]); ipos = (ipos - 1) & 255; epos = (epos - 1) & 0x7ffff;
}
}
