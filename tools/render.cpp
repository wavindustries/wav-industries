// sp303render <firmware-folder> <effect 0-25> <k1> <k2> <k3> <in.f32> <out.f32>   (interleaved stereo float32, 44.1 kHz)
#include "../core/Engine.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
int main(int c, char** v) {
    sp303::Firmware fw; std::string e;
    if (c < 2 || !fw.loadFolder(v[1], e)) { std::fprintf(stderr, "firmware: %s\n", c < 2 ? "usage: sp303render <folder> <fx> <k1> <k2> <k3> <in> <out>" : e.c_str()); return 1; }
    if (c < 8) { for (int i = 0; i < 26; ++i) std::printf("%2d %-16s %s / %s / %s\n", i, sp303::kEffects[i].name, sp303::kEffects[i].knob[0], sp303::kEffects[i].knob[1], sp303::kEffects[i].knob[2]); return 0; }
    sp303::Engine en(fw); for (int k = 0; k < 3; ++k) en.setKnob(k, std::atoi(v[3 + k]));
    if (!en.select(std::atoi(v[2]))) { std::fprintf(stderr, "%s at pc %x\n", en.lastError(), en.cpu.lastPc()); return 2; }
    std::ifstream f(v[6], std::ios::binary); std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    const auto* s = reinterpret_cast<const float*>(b.data()); const int n = int(b.size() / 8);
    std::vector<float> l(n), r(n), ol(n), orr(n), o(2 * n);
    for (int i = 0; i < n; ++i) { l[i] = s[2 * i]; r[i] = s[2 * i + 1]; }
    en.process(l.data(), r.data(), ol.data(), orr.data(), n);
    for (int i = 0; i < n; ++i) { o[2 * i] = ol[i]; o[2 * i + 1] = orr[i]; }
    std::ofstream(v[7], std::ios::binary).write(reinterpret_cast<char*>(o.data()), long(o.size() * 4));
    if (*en.lastError()) { std::fprintf(stderr, "%s at pc %x\n", en.lastError(), en.cpu.lastPc()); return 3; }
}
