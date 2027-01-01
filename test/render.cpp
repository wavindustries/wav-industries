#include "../Source/Engine.h"
#include <cstdio>
#include <cassert>
static void wav(const char* f, const std::vector<float>& x) {
    FILE* o = fopen(f, "wb"); uint32_t sr = 48000, n = x.size() * 2, r = 36 + n, br = sr * 2, s16 = 16; uint16_t one = 1, two = 2, bits = 16;
    fwrite("RIFF",1,4,o); fwrite(&r,4,1,o); fwrite("WAVEfmt ",1,8,o); fwrite(&s16,4,1,o); fwrite(&one,2,1,o); fwrite(&one,2,1,o);
    fwrite(&sr,4,1,o); fwrite(&br,4,1,o); fwrite(&two,2,1,o); fwrite(&bits,2,1,o); fwrite("data",1,4,o); fwrite(&n,4,1,o);
    for (float v : x) { int16_t s = (int16_t) (std::max(-1.f, std::min(1.f, v)) * 32000); fwrite(&s,2,1,o); } fclose(o);
}
int main() {
    nosum::Engine e; e.prepare(48000); nosum::Params p; std::vector<float> out;
    auto run = [&](double secs) { std::vector<float> b((size_t) (secs * 48000)); e.process(b.data(), (int) b.size(), p); out.insert(out.end(), b.begin(), b.end()); };
    // 1: the ten keys, like the start of the demo recordings
    for (int i = 0; i < 10; ++i) { e.noteOn(i, nosum::kKeySemis[i]); run(0.18); e.noteOff(i); run(0.12); }
    run(0.5);
    // 2: sequencer with a rest, speeding up, then a pitch sweep
    p.mode = nosum::KeysAndSequencer; const int s[10] = {0,2,4,-1,7,6,4,-1,2,1}; std::copy(s, s+10, p.steps);
    p.stepSeconds = 0.25; run(5);
    for (int i = 0; i < 300; ++i) { p.stepSeconds = 0.25 * std::pow(0.13, i / 300.0); run(0.02); }
    run(2);
    for (int i = 0; i < 200; ++i) { p.pitchSemis = 7 * std::sin(i / 200.0 * 2 * M_PI); run(0.02); }
    wav("preview.wav", out);
    float peak = 0; for (float v : out) { assert(std::isfinite(v)); peak = std::max(peak, std::fabs(v)); }
    printf("peak %.3f, %.1f s\n", peak, out.size() / 48000.0);
}
