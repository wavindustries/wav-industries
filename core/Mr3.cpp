#include "Mr3.h"
#include <algorithm>
namespace sp404 {
namespace {
constexpr int kShift[4] = {11, 10, 9, 5};
inline int32_t sat24(int32_t v) { return v > 0x7fffff ? 0x7fffff : v < -0x800000 ? -0x800000 : v; }
inline int32_t raw24(int32_t v) { return int32_t(uint32_t(v) << 8) >> 8; }
inline int32_t wrap30(int64_t v) { return int32_t(uint32_t(uint64_t(v)) << 2) >> 2; }
inline int32_t sx12(uint32_t v) { return int32_t(v << 20) >> 20; }
}
void Mr3::clear() {
    std::fill(eram.begin(), eram.end(), 0); std::fill(iram, iram + 256, 0); std::fill(R, R + 4, 0); A = B = last = latch = vofs = frac = mail = 0; clearLine();
}
void Mr3::clearLine() { std::fill(line.begin(), line.end(), 0); lineIn[0] = lineIn[1] = lineOut[0] = lineOut[1] = 0; }
void Mr3::setLine(unsigned length, unsigned divider) { lineLen = std::clamp(length, 1u, unsigned(kLine / 2 - 1)); lineDiv = std::max(1u, divider); }
// Word: delay field 31-27 | opcode 26-22 | address 21-14 | shift 13-12 | coefficient 11-0
void Mr3::decode(uint32_t a) {
    const uint32_t w = prog[a], op = w >> 22 & 31, f = w & 0xfff; Ins i{};
    i.mem = uint8_t(w >> 14); i.sh = uint8_t(kShift[w >> 12 & 3]); i.c = sx12(f); i.toB = op & 16; i.rep = op & 1; i.store = op & 2; i.target = uint16_t(w & 0x1ff);
    i.imm = i.mem >= 1 && i.mem <= 4 ? 0x10 << (6 * (i.mem - 1)) : 0;
    // A word after a "read" or "write" start carries delay address bits instead of a start of its own.
    const uint32_t before = a ? prog[a - 1] >> 27 : 0; bool follows = false;
    uint32_t k = a; while (k > 0 && prog[k - 1] >> 27) --k;
    for (; k < a; ++k) follows = !follows && ((prog[k] >> 29) == 2 || (prog[k] >> 29) == 3);
    if (!follows) { i.eMode = uint8_t(w >> 29); if (i.eMode > 3) i.eMode = 0; } else i.addr = (before & 3) << 13 | (w >> 27) << 8 | i.mem;
    if (i.eMode == 1) i.addr = (w >> 27 & 1) ? 0 : 1;
    if (!(w & 0x7ffffff)) i.kind = kNop;
    else if (op == 31) {
        i.toB = f & 0x80; i.rep = f & 1;
        if (!(f & 0x40)) { i.reg = uint8_t(f >> 4 & 3); i.sub = uint8_t(f >> 2 & 3); i.kind = i.sub == 3 ? kLowCoef : kCoef; i.store = i.sub != 3 && (f & 2); if (i.sub == 3) i.sub = (f & 2) ? 2 : 0; }
        else { i.store = false; i.c = sx12(f & 0xf00);
            switch (f >> 4 & 3) { case 0: i.kind = kShape; i.sub = uint8_t(f >> 1 & 7); break; case 1: i.kind = kFromLine; i.sub = uint8_t(f >> 1 & 1); break;
                case 2: i.kind = kLowCoef; i.reg = uint8_t(f >> 1 & 3); i.sub = 1; break; default: i.kind = kLatch; break; } }
    } else if (op == 15) {
        i.toB = i.mem & 0x80; i.rep = i.store = false; const unsigned q = i.mem & 0x7f;
        if (q == 0x40) { i.kind = kLowImm; i.c = int32_t(f & 0x7ff); } else if (q < 8) { i.kind = kJump; i.sub = uint8_t(q); }
        else if (q >= 0x28 && q < 0x2c) { i.kind = kLoad; i.reg = uint8_t(q - 0x28); } else if (q == 0x0a) i.kind = kOffset;
        else if (q == 0x10 || q == 0x11) { i.kind = kToLine; i.sub = uint8_t(q & 1); } else i.kind = q == 0x20 ? kReport : kOther;
    } else { i.kind = kMac; i.abs = (op & 12) == 8; i.other = (op & 12) == 12; i.delay = (op & 12) == 4; if (i.other) i.store = true; if (i.delay && !follows) i.addr = ~0u; }
    ins[a] = i;
}
void Mr3::setWord(uint32_t a, uint32_t w) {
    if (prog[a &= 0x1ff] == w) return;
    prog[a] = w; do decode(a); while (++a < kWords && prog[a - 1] >> 27);
}
void Mr3::host(uint32_t cmd, uint32_t d) {
    const uint32_t a = cmd & 0x1ff, w = prog[a], keep = 0xffffc000;
    switch (cmd & 0x1e00) {
    case 0x200: setWord(a, d); break;
    case 0x600: setWord(a, (w & keep) | (d >> 8 & 3) << 12 | (d & 255) << 4); break;                // 8-bit coefficient
    case 0x800: setWord(a, (w & keep) | (d & 0x3fff)); break;                                      // 12-bit
    case 0xa00: { const uint32_t s = (d >> 23 & 3) << 12; setWord(a, (w & keep) | s | (d >> 11 & 0xfff));     // 23-bit, over two words
        if (a + 1 < kWords) { setWord(a + 1, (prog[a + 1] & keep) | s | (d & 0x7ff)); }
        break; }
    default: break; }                                                                                 // resets and mixer registers
}
void Mr3::process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR) {
    auto at = [&](unsigned m) -> int32_t& { return iram[(m + ipos) & 255]; };
    at(0x0e) = sat24(inL); at(0x0f) = sat24(inR);
    int32_t hA[3] = {A, A, A}, hB[3] = {B, B, B}; unsigned hp = 0;
    uint32_t pc = kFirst; int jump = -1; bool jumpNext = false;
    unsigned kill = 0, cmpIn = 0, cmpA = 0, cmpB = 0; bool cmpToB = false;      // kill: bit n set = operand reads zero n instructions from now
    for (uint32_t slot = kFirst; slot < kWords; ++slot) {           // fixed time per sample; programs idle in a loop when done early
        if (jump >= 0) { if (!jumpNext) { pc = uint32_t(jump); jump = -1; } else jumpNext = false; }
        if (pc >= kWords) break;
        const Ins& i = ins[pc++]; const bool dead = kill & 1; kill >>= 1;
        const int32_t src = i.toB ? hB[hp] : hA[hp];
        if (i.kind != kNop) {
            int32_t m = 0, c = i.c; bool acc = true, low = false;
            switch (i.kind) {
            case kMac:
                if (i.delay) { if (i.addr != ~0u) { int32_t& e = eram[(epos + i.addr) & (kDelay - 1)]; if (i.store) e = sat24(src); m = e; } }
                else { if (i.store) m = at(i.mem) = sat24(i.other ? (i.toB ? hA[hp] : hB[hp]) : src); else m = i.imm ? i.imm : at(i.mem);
                    if (i.abs && m < 0) m = sat24(-m); }
                break;
            case kCoef: case kLowCoef: {
                int32_t k = R[i.reg]; if (i.sub == 1) k = ~k; else if (i.sub == 2) k = k >= 0 ? 0x7fffff - k : ~(k & 0x7fffff);
                if (i.kind == kLowCoef) { low = true; m = last >> 11; c = k >> 1 & 0x7ff; }
                else { c = k >> 12; if (i.store) m = at(i.mem) = sat24(src); else m = i.imm ? i.imm : at(i.mem); }
                break; }
            case kLowImm: low = true; m = last >> 11; break;
            case kShape:
                m = i.imm ? i.imm : at(i.mem);
                switch (i.sub) { case 0: m = m < 0 ? -0x800000 : 0x7fffff; break; case 1: m = std::max(0, m); break; case 3: m = at(i.mem) = raw24(src); break; case 4: m = at(i.mem) = std::max(0, sat24(src)); break;
                    case 5: cmpIn = 2; cmpA = 2; cmpB = 3; cmpToB = i.toB; break; case 6: cmpIn = 2; cmpA = 2; cmpB = 2; cmpToB = i.toB; break; case 7: cmpIn = 2; cmpA = 1; cmpB = 1; cmpToB = i.toB; break; default: break; }
                break;
            case kFromLine: m = at(i.mem) = lineOut[i.sub]; break;
            case kLatch: m = latch; c = (i.rep ? 0x7fffff - frac : frac) >> 12; break;
            case kJump: { const bool go = i.sub == 0 || (i.sub == 1 && src >= 0) || (i.sub == 2 && src < 0) || (i.sub == 4 && src != 0); if (go) { jump = i.target; jumpNext = true; } acc = false; break; }
            case kToLine: lineIn[i.sub] = sat24(src); acc = false; break;
            case kLoad: R[i.reg] = sat24(src); acc = false; break;
            case kOffset: vofs = src; frac = (src & 0xfff) << 11; acc = false; break;
            case kReport: mail = sat24(src); acc = false; break;
            default: acc = false; break; }
            if (acc) {
                if (dead) m = 0;
                if (!low) last = m;
                int32_t& d = i.toB ? B : A; d = wrap30((i.rep ? 0 : int64_t(d)) + ((int64_t(m) * c) >> i.sh));
            }
        }
        // A comparison judges the accumulator one instruction later, then mutes one of two groups of operands.
        if (cmpIn && !--cmpIn) { const bool neg = (cmpToB ? B : A) < 0; const unsigned g1 = ((1u << cmpA) - 1) << 3, g2 = ((1u << cmpB) - 1) << (3 + cmpA); kill |= neg ? g2 : g1; }
        if (i.eMode == 1) latch = eram[(epos + uint32_t(vofs >> 12) + i.addr) & (kDelay - 1)];
        hA[hp] = A; hB[hp] = B; if (++hp == 3) hp = 0;
    }
    outL = at(0x0a); outR = at(0x0c);
    ipos = (ipos - 1) & 255; epos = (epos - 1) & (kDelay - 1);
    if (++lineN >= lineDiv) { lineN = 0; for (unsigned k = 0; k < 2; ++k) { line[2 * lineW + k] = lineIn[k]; lineOut[k] = line[2 * ((lineW - lineLen) & (kLine / 2 - 1)) + k]; } lineW = (lineW + 1) & (kLine / 2 - 1); }
}
}
