#include "Firmware.h"
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
namespace sp303 {
static bool vlq(const uint8_t* d, size_t n, size_t& p, uint32_t& v) {
    v = 0;
    for (int i = 0; i < 4 && p < n; ++i) { const uint8_t b = d[p++]; v = v << 7 | (b & 127); if (!(b & 128)) return true; }
    return false;
}
bool Firmware::addMidiFile(const uint8_t* d, size_t n, std::string& err) {
    if (image.empty()) image.assign(kSize, 0xff);
    if (n < 22 || std::memcmp(d, "MThd", 4) || std::memcmp(d + 14, "MTrk", 4)) { err = "not a format-0 MIDI file"; return false; }
    size_t p = 22; int block = -1; size_t count = 0; uint32_t sum = 0; int expected = -1;
    std::vector<uint8_t> tmp(kBlock, 0xff);
    while (p < n) {
        uint32_t dt, len;
        if (!vlq(d, n, p, dt) || p >= n) break;
        const uint8_t s = d[p++];
        if (s == 0xff) {
            if (p >= n) break;
            const uint8_t type = d[p++];
            if (!vlq(d, n, p, len) || len > n - p) break;
            if (type == 1) { const std::string t(reinterpret_cast<const char*>(d + p), len); const auto q = t.find("CHECK SUM = ");
                if (q != std::string::npos) expected = int(std::strtol(t.c_str() + q + 12, nullptr, 16)); }
            p += len;
            if (type == 0x2f) break;
        } else if (s == 0xf0) {
            if (!vlq(d, n, p, len) || len > n - p) break;
            const uint8_t* b = d + p; p += len;
            // 41 dev 00 44 12 | 00 a1 a2 a3 | 7-bit packed data | checksum F7
            if (len < 12 || b[0] != 0x41 || b[3] != 0x44 || b[4] != 0x12) continue;
            uint32_t c = 0; for (uint32_t i = 5; i + 1 < len; ++i) c += b[i];
            if (c & 127) { err = "SysEx checksum error"; return false; }
            uint32_t addr = (uint32_t(b[6]) << 14 | uint32_t(b[7]) << 7 | b[8]) - kBase;
            if (addr >= kSize) { err = "address out of range"; return false; }
            if (block < 0) block = int(addr / kBlock);
            uint32_t o = addr - uint32_t(block) * kBlock;
            for (uint32_t i = 9; i < len - 2; i += 8)
                for (uint32_t j = 0; j < 7 && i + 1 + j < len - 2; ++j) {
                    const uint8_t v = uint8_t(b[i + 1 + j] | ((b[i] >> j & 1) << 7));
                    if (o >= kBlock) { err = "block overrun"; return false; }
                    tmp[o++] = v; sum += v; ++count;
                }
        } else { err = "unexpected MIDI event"; return false; }
    }
    if (block < 0 || count != kBlock || expected < 0) { err = "not an SP-303 update file"; return false; }
    if ((sum & 0xffff) != uint32_t(expected)) { err = "block checksum mismatch"; return false; }
    std::memcpy(image.data() + block * kBlock, tmp.data(), kBlock);
    blocks |= 1u << block;
    if (valid() && std::memcmp(image.data() + 0x10, "BOSS SP303\0Ver.1.02", 19)) { err = "only SP-303 Ver.1.02 is supported"; blocks = 0; return false; }
    return true;
}
bool Firmware::loadFolder(const std::string& dir, std::string& err) {
    for (int i = 1; i <= 8; ++i) {
        std::ifstream f(dir + "/_0000" + std::to_string(i) + ".mid", std::ios::binary);
        if (!f) { err = "missing _0000" + std::to_string(i) + ".mid"; return false; }
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
        if (!addMidiFile(b.data(), b.size(), err)) return false;
    }
    if (!valid()) err = "incomplete firmware";
    return valid();
}
}
