#pragma once
// Loads the SP-303 v1.02 system update (the eight _0000N.mid files, in any order)
// and rebuilds the flash image. No Roland data is contained in this project.
#include <cstdint>
#include <string>
#include <vector>
namespace sp303 {
struct Firmware {
    static constexpr uint32_t kBase = 0x100000, kSize = 0x80000, kBlock = 0x10000;
    std::vector<uint8_t> image;            // flash, mapped at kBase
    bool valid() const { return blocks == 0xff; }
    // Feed one Standard MIDI File. Returns false and sets error if it is not an update file.
    bool addMidiFile(const uint8_t* data, size_t size, std::string& error);
    // Load from eight files in a folder, or a raw 512 KB image.
    bool loadFolder(const std::string& dir, std::string& error);
    uint8_t  u8 (uint32_t a) const { a -= kBase; return a < image.size() ? image[a] : 0; }
    uint16_t u16(uint32_t a) const { return uint16_t(u8(a) | u8(a + 1) << 8); }
    uint32_t u32(uint32_t a) const { return u16(a) | uint32_t(u16(a + 2)) << 16; }
private:
    unsigned blocks = 0;
};
}
