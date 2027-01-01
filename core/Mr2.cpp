#include "Mr2.h"
#include <algorithm>
#include <cstring>
namespace sp303 {
namespace {
constexpr int kShift[4] = {7, 6, 5, 3};
inline int32_t sat24(int32_t v) { return v > 0x7fffff ? 0x7fffff : v < -0x800000 ? -0x800000 : v; }
inline int32_t raw24(int32_t v) { return int32_t(uint32_t(v) << 8) >> 8; }
inline int32_t wrap30(int64_t v) { return int32_t(uint32_t(v) << 2) >> 2; }
// 16-bit delay word: 14-bit mantissa, 2-bit exponent (assumed to match the ESP codec).
inline int16_t pack(int32_t v) {
    for (int e = 0; e < 4; ++e) { const int32_t m = v >> (4 + 2 * e); if (m >= -8192 && m <= 8191) return int16_t((m & 0x3fff) | e << 14); }
    return 0;
}
inline int32_t unpack(int16_t w) { const uint16_t u = uint16_t(w); return (int32_t(u & 0x1fff) - int32_t(u & 0x2000)) * (1 << (4 + 2 * (u >> 14))); }
enum Kind : uint8_t { kNop, kMac, kAlt, kMul, kSpecial };
}
void Mr2::clear() {
    std::fill(eram.begin(), eram.end(), int16_t(0)); std::memset(iram, 0, sizeof iram);
    std::memset(hA, 0, sizeof hA); std::memset(hB, 0, sizeof hB); std::memset(R, 0, sizeof R);
    A = B = prevA = ewl = latch = vofs = 0; ipos = epos = 0; hp = 0;
}
// Immediate-coefficient edits on plain multiply words need no re-decode.
void Mr2::live(uint32_t a) { if (ins[a].kind == kMac || ins[a].kind == kAlt) ins[a].c = int8_t(prog[a] & 255); if (!dirty && (!ins[a].used || ins[a].kind == kMul || ins[a].kind == kSpecial)) dirty = true; }
void Mr2::setCoef15(uint32_t a, int v) { if (a + 1 < kWords) setCoef15(a, v, prog[a] >> 8 & 3); }
void Mr2::setCoef15(uint32_t a, int v, unsigned s) {
    if (a + 1 >= kWords) return;
    prog[a]     = (prog[a] & 0xfffc00) | (s & 3) << 8 | (uint32_t(v) >> 8 & 255);
    prog[a + 1] = (prog[a + 1] & 0xfffc00) | (s & 3) << 8 | (uint32_t(v) >> 1 & 127);
    dirty = true;
}
void Mr2::setEramField(uint32_t a, uint32_t ad, unsigned mode) {
    if (a + 5 >= kWords) return;
    const uint32_t f[6] = {(mode & 3) | (ad & 1) << 2, ad >> 1 & 7, ad >> 4 & 7, ad >> 7 & 7, ad >> 10 & 7, ad >> 13 & 7};
    for (int i = 0; i < 6; ++i) prog[a + i] = (prog[a + i] & 0x1fffff) | f[i] << 21;
    dirty = true;
}
uint32_t Mr2::eramAddress(uint32_t a) const {
    if (a + 5 >= kWords) return 0;
    uint32_t v = prog[a] >> 23 & 1; for (int i = 1; i < 6; ++i) v |= (prog[a + i] >> 21 & 7) << (3 * i - 2);
    return v;
}
void Mr2::decode() {
    dirty = false;
    for (uint32_t a = 0; a < kWords; ++a) {
        const uint32_t w = prog[a] & 0x1fffff; Ins& i = ins[a];
        i.op = uint8_t(w >> 17); i.mem = uint8_t(w >> 10 & 127); i.sh = uint8_t(w >> 8 & 3); i.flags = uint8_t(w); i.c = int8_t(w & 255);
        i.target = uint16_t(w & 0x1ff); i.used = w != 0; i.eStart = 0;
        i.imm = i.mem >= 1 && i.mem <= 4 ? 0x10 << (6 * (i.mem - 1)) : 0;
        i.kind = !w ? kNop : i.op < 8 ? kMac : i.op == 11 ? kMul : i.op == 15 ? kSpecial : kAlt;
    }
    for (uint32_t a = kFirst; a + 9 < kWords; ) {
        const unsigned mode = prog[a] >> 21 & 3;
        // A transfer starts where the mode bits are set; its address occupies the next five words.
        if (!mode) { ++a; continue; }
        // The high address bits of a muted transfer can look like a start: the loader always un-mutes those, so they do not occur here.
        const uint32_t ad = eramAddress(a); ins[a].eAddr = uint16_t(ad);
        if (mode == 3) {
            uint32_t m = 0; for (int b = 1; b < 16; b += 3) if (ad >> b & 1) m |= 7u << b;
            if (ad >> 1 & 1) m |= 1;
            ins[a].eMask = uint16_t(m); ins[a].eStart = (ad >> 8 & 1) ? 4 : 3;      // 3: read+offset, 4: write+offset
        } else ins[a].eStart = uint8_t(mode);                                          // 1: read, 2: write
        a += 6;
    }
}
void Mr2::process(int32_t inL, int32_t inR, int32_t& outL, int32_t& outR) {
    if (dirty) decode();
    auto at = [&](unsigned m) -> int32_t& { return iram[(m + ipos) & 127]; };
    at(0x38) = sat24(inL); at(0x39) = sat24(inR);
    uint32_t pc = kFirst; int jump = -1, jumpIn = 0;
    int cmpAge = 99; bool cmpNeg = false;
    struct { int age = -1; uint8_t type = 0; uint32_t addr = 0; } tx[2];
    for (uint32_t slot = kFirst; slot < kWords; ++slot) {
        if (jump >= 0 && jumpIn-- == 0) { pc = uint32_t(jump); jump = -1; }
        if (pc >= kWords) break;
        const Ins& i = ins[pc++];
        // --- delay RAM sequencer: runs on the program word stream
        if (i.eStart) {
            auto& t = tx[0].age < 0 ? tx[0] : tx[1];
            t.age = 0; t.type = i.eStart;
            t.addr = i.eStart < 3 ? epos + uint32_t(i.eAddr) * 4 :  /* immediate addresses count in 4-sample units */ 0x80000000u | uint32_t(&i - ins);
        }
        for (auto& t : tx) if (t.age >= 0) {
            if (t.age == 1 && t.type >= 3) { const Ins& s = ins[t.addr & 0x1ff]; t.addr = (epos & ~uint32_t(s.eMask)) + uint32_t(vofs >> 11) + (s.eAddr & 1); }
        }
        const int32_t sA = hA[hp], sB = hB[hp];           // accumulators as of three instructions ago
        if (i.kind != kNop) {
            int32_t m = i.imm ? i.imm : at(i.mem), c = i.c; int sh = kShift[i.sh];
            bool toB = false, rep = false, cmp = false, acc = true;
            switch (i.kind) {
            case kMac:
                rep = i.op & 1; toB = i.op & 4;
                if (i.op & 2) m = at(i.mem) = sat24(toB ? sB : sA);
                break;
            case kAlt:
                rep = true;
                switch (i.op) {
                case 8:  m = at(i.mem) = raw24(sA); break;                       // store wrapped (phase accumulators)
                case 9:  m = m < 0 ? sat24(-m) : m; break;                       // |x|
                case 10: m = at(i.mem) = sat24(sA); m = m < 0 ? sat24(-m) : m; break;
                case 12: m = at(i.mem) = std::max(0, sat24(sA)); break;
                case 13: m = std::max(0, m); break;                              // uncertain, one use only
                case 14: m = m < 0 ? -0x800000 : 0x7fffff; break;                // sign
                default: break; }
                break;
            case kMul: {
                const unsigned f = i.flags; toB = f & 2; rep = !(f & 1);
                int32_t k;
                if ((f & 0x30) == 0x30) { m = at(i.mem | 0x10) = latch; k = R[0]; if (f & 8) k = k >= 0 ? 0x7fffff - k : ~(k & 0x7fffff); }
                else {
                    k = R[(f & 0x20) ? 2 : f >> 7];
                    const unsigned t = f & 0x18;
                    if (t == 0x18) { cmp = true; k = 0x400000; }
                    else if (t == 0x10) k = k >= 0 ? 0x7fffff - k : ~(k & 0x7fffff);
                    else if (t == 0x08) k = ~k;
                    if (f & 4) m = at(i.mem) = sat24(toB ? sB : sA);
                }
                if (f & 0x40) { m = prevA >> 7; c = k >> 9 & 127; } else c = k >> 16;
                break; }
            case kSpecial: {
                toB = i.mem & 0x10; rep = !(i.mem & 0x20);
                const int32_t src = toB ? sB : sA; const unsigned s = i.mem;
                switch (s & 0x4f) {
                case 0x00: jump = i.target; jumpIn = 1; acc = false; break;
                case 0x01: if (src >= 0) { jump = i.target; jumpIn = 1; } acc = false; break;
                case 0x02: if (src <  0) { jump = i.target; jumpIn = 1; } acc = false; break;
                case 0x05: m = prevA >> 7; break;                                 // low half of a 15-bit coefficient
                case 0x06: ewl = sat24(src); acc = false; break;
                case 0x09: m = R[0] = sat24(src); acc = false; break;
                case 0x0a: m = R[1] = sat24(src); acc = false; break;
                case 0x45: m = R[2] = sat24(src); acc = false; break;
                case 0x47: vofs = src; R[0] = (src & 0x7ff) << 12; acc = false; break;
                case 0x4e: case 0x4f: m = at(0x70 | (s & 15)) = latch; break;
                case 0x4c: case 0x4d: m = 0; break;                               // codec / sampler inputs, routed by the system program
                default: acc = false; break; }
                break; }
            default: break; }
            if (!cmp && ((!cmpNeg && cmpAge >= 2 && cmpAge <= 4) || (cmpNeg && (cmpAge == 5 || cmpAge == 6)))) m = 0;
            // The low-half operand comes from the previous multiplier input.
            const bool low = (i.kind == kMul && (i.flags & 0x40)) || (i.kind == kSpecial && (i.mem & 0x4f) == 0x05);
            if (!low) prevA = m;
            if (acc) { int32_t& d = toB ? B : A; d = wrap30((rep ? 0 : int64_t(d)) + ((int64_t(m) * c) >> sh)); }
            if (cmp) { cmpAge = 0; cmpNeg = (toB ? B : A) < 0; }
        }
        if (cmpAge < 99) ++cmpAge;
        hA[hp] = A; hB[hp] = B; if (++hp == 3) hp = 0;
        for (auto& t : tx) if (t.age >= 0) {
            const bool wr = t.type == 2 || t.type == 4;
            if (wr && t.age == 8) { auto& w = eram[t.addr & 0xffff]; w = pack(ewl); latch = unpack(w); t.age = -1; }
            else if (!wr && t.age == 9) { latch = unpack(eram[t.addr & 0xffff]); t.age = -1; }
            else ++t.age;
        }
    }
    outL = at(0x1d); outR = at(0x1f);
    ipos = (ipos - 1) & 127; epos = (epos - 1) & 0xffff;
}
}
