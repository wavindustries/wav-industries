// NOSUM engine: plain C++, no JUCE, so it can be tested on its own.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace nosum {
constexpr int kSteps = 10, kNotes = 10, kFir = 1024;
// Semitones above the lowest key for the ten white keys, C to E.
constexpr int kKeySemis[kNotes] = { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16 };
constexpr double kBaseHz = 525.0;   // lowest key, measured from demo recordings

enum Mode { Off = 0, Keys = 1, KeysAndSequencer = 2 };

struct Params {
    int mode = Keys, range = 10, volume = 2;      // volume: 0 lo, 1 med, 2 hi
    int steps[kSteps] = { -1,-1,-1,-1,-1,-1,-1,-1,-1,-1 };  // -1 = no peg (rest)
    double stepSeconds = 0.18, pitchSemis = 0.0, pulseWidth = 0.08, speaker = 0.7;
    bool sync = false, hostPlaying = false;
    double ppq = 0.0, bpm = 120.0, stepQuarters = 0.25;
};

// Minimum-phase FIR of the small speaker, estimated from the demo recordings.
inline std::vector<float> makeSpeaker(double sr, double amount) {
    static const double F[] = {60,200,300,420,520,700,850,950,1150,1400,1700,2100,2600,3200,3800,4500,5500,7000,9000,11000,16000,96000};
    static const double G[] = {-50,-26,-10,0,-3,-12,-18,-23,-22,-17,-15,-21,-21,-20,-24,-33,-31,-35,-35,-44,-55,-70};
    const int N = 8192; using C = std::complex<double>;
    auto fft = [](std::vector<C>& a, bool inv) {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
        for (size_t len = 2; len <= n; len <<= 1) {
            const C w = std::polar(1.0, (inv ? 2.0 : -2.0) * M_PI / (double) len);
            for (size_t i = 0; i < n; i += len) { C z = 1; for (size_t k = 0; k < len / 2; ++k, z *= w) { C u = a[i+k], v = a[i+k+len/2] * z; a[i+k] = u+v; a[i+k+len/2] = u-v; } }
        }
        if (inv) for (auto& x : a) x /= (double) n;
    };
    std::vector<C> c(N);
    for (int i = 0; i <= N/2; ++i) {
        double f = std::max(F[0], std::min(96000.0, i * sr / N)); int k = 0; while (F[k+1] < f) ++k;
        double t = std::log(f / F[k]) / std::log(F[k+1] / F[k]);
        double db = (G[k] + t * (G[k+1] - G[k])) * amount;
        c[i] = db * std::log(10.0) / 20.0; if (i > 0 && i < N/2) c[N-i] = c[i];
    }
    fft(c, true);
    for (int i = 1; i < N/2; ++i) c[i] *= 2.0;
    for (int i = N/2 + 1; i < N; ++i) c[i] = 0.0;
    fft(c, false); for (auto& x : c) x = std::exp(x); fft(c, true);
    std::vector<float> h(kFir); double e = 0;
    for (int i = 0; i < kFir; ++i) { h[i] = (float) c[i].real(); }
    for (int i = kFir*3/4; i < kFir; ++i) h[i] *= (float) (0.5 + 0.5 * std::cos(M_PI * (i - kFir*3/4) / (kFir/4)));
    // Match loudness at the keyboard's fundamental range.
    for (double f : {525.0, 700.0, 1000.0, 1300.0}) { C s = 0; for (int i = 0; i < kFir; ++i) s += (double) h[i] * std::polar(1.0, -2*M_PI*f*i/sr); e += std::norm(s); }
    const float g = (float) (1.0 / std::sqrt(e / 4.0));
    for (auto& x : h) x *= std::min(g, 4.0f);
    return h;
}

class Engine {
public:
    void prepare(double newSr) { sr = newSr; builtAmount = -1; reset(); }
    void reset() { phase = 0; env = 0; seqPos = 0; stepIndex = 0; dc = lastIn = 0; held.clear(); hist.assign(2*kFir, 0.f); histPos = 0; currentStep = -1; }
    // semis: semitones above the lowest key. id: anything unique (MIDI note, UI key).
    void noteOn(int id, int semis) { noteOff(id); held.push_back({ id, semis }); }
    void noteOff(int id) { held.erase(std::remove_if(held.begin(), held.end(), [id](const Held& h) { return h.id == id; }), held.end()); }
    void allNotesOff() { held.clear(); }
    int playingStep() const { return currentStep; }

    void process(float* out, int n, const Params& p) {
        if (p.speaker != builtAmount) { fir = makeSpeaker(sr, p.speaker); builtAmount = p.speaker; }
        const double quartersPerSample = p.bpm / 60.0 / sr;
        const float vol = p.volume == 0 ? 0.18f : p.volume == 1 ? 0.4f : 0.8f;
        for (int i = 0; i < n; ++i) {
            int semis = 0; bool gate = false; currentStep = -1;
            const bool seqOn = p.mode == KeysAndSequencer && (!p.sync || p.hostPlaying);
            if (seqOn) {
                if (p.sync) {
                    const double pos = (p.ppq + i * quartersPerSample) / p.stepQuarters;
                    const long long s = (long long) std::floor(pos + 1e-9);
                    stepIndex = (int) (((s % p.range) + p.range) % p.range);
                } else {
                    seqPos += 1.0 / (p.stepSeconds * sr);
                    if (seqPos >= 1.0) { seqPos -= std::floor(seqPos); ++stepIndex; }
                    stepIndex %= p.range;
                }
                currentStep = stepIndex;
                const int note = p.steps[stepIndex];
                if (note >= 0 && note < kNotes) { semis = kKeySemis[note]; gate = true; }
            } else { seqPos = 0; stepIndex = 0; }
            // One oscillator: a held key takes it over from the sequencer.
            if (p.mode != Off && !held.empty()) { semis = held.back().semis; gate = true; }

            if (gate) freq = kBaseHz * std::pow(2.0, (semis + p.pitchSemis) / 12.0);
            env += ((gate ? 1.0 : 0.0) - env) * (1.0 - std::exp(-1.0 / (0.0012 * sr)));

            const double dt = std::min(freq / sr, 0.45), w = p.pulseWidth;
            phase += dt; if (phase >= 1.0) phase -= 1.0;
            double v = phase < w ? 1.0 : 0.0;
            v += blep(phase, dt) - blep(std::fmod(phase + 1.0 - w, 1.0), dt);
            v -= w;
            double s = v * env;
            const double y = s - lastIn + 0.995 * dc; lastIn = s; dc = y;

            float o = (float) y;
            if (p.speaker > 0.001) {
                histPos = histPos == 0 ? kFir - 1 : histPos - 1;
                hist[histPos] = hist[histPos + kFir] = o;
                float acc = 0; const float* h = hist.data() + histPos;
                for (int k = 0; k < kFir; ++k) acc += fir[k] * h[k];
                o = acc;
            }
            out[i] = std::tanh(o * vol);
        }
    }
private:
    static double blep(double t, double dt) {
        if (t < dt) { t /= dt; return 0.5 * (t + t - t*t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return 0.5 * (t*t + t + t + 1.0); }
        return 0.0;
    }
    struct Held { int id, semis; };
    std::vector<Held> held;
    std::vector<float> fir, hist;
    double sr = 48000, phase = 0, freq = kBaseHz, env = 0, seqPos = 0, dc = 0, lastIn = 0, builtAmount = -1;
    int stepIndex = 0, histPos = 0, currentStep = -1;
};
}
