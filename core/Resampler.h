#pragma once
// Streaming stereo windowed-sinc resampler (fixed ratio).
#include <algorithm>
#include <cmath>
#include <vector>
namespace sp303 {
class Resampler {
public:
    static constexpr int kHalf = 24, kPhases = 256;
    void prepare(double inRate, double outRate) {
        step = inRate / outRate; const double fc = std::min(1.0, outRate / inRate) * 0.94; const double pi = 3.14159265358979323846;
        table.assign(size_t((kPhases + 1) * 2 * kHalf), 0.f);
        for (int p = 0; p <= kPhases; ++p) { double sum = 0; float* t = &table[size_t(p * 2 * kHalf)];
            for (int i = 0; i < 2 * kHalf; ++i) { const double x = i - kHalf + 1 - double(p) / kPhases, u = x / kHalf;
                const double w = std::fabs(u) >= 1 ? 0 : 0.42 + 0.5 * std::cos(pi * u) + 0.08 * std::cos(2 * pi * u);
                const double s = std::fabs(x) < 1e-9 ? fc : std::sin(pi * fc * x) / (pi * x); t[i] = float(s * w); sum += s * w; }
            for (int i = 0; i < 2 * kHalf; ++i) t[i] = float(t[i] / sum); }
        std::fill(hist, hist + 8 * kHalf, 0.f); pos = 0; frac = 0;
    }
    // Push one input frame; calls sink(l, r) for every output frame that becomes due.
    template <class F> void push(float l, float r, F&& sink) {
        constexpr int n = 2 * kHalf;
        hist[pos] = hist[pos + n] = l; hist[2 * n + pos] = hist[3 * n + pos] = r; pos = (pos + 1) % n;
        while (frac < 1.0) { const double ph = frac * kPhases; const int p = int(ph); const float a = float(ph - p);
            const float *t0 = &table[size_t(p * n)], *t1 = t0 + n, *hl = hist + pos, *hr = hist + 2 * n + pos; float sl = 0, sr = 0;
            for (int i = 0; i < n; ++i) { const float c = t0[i] + a * (t1[i] - t0[i]); sl += c * hl[i]; sr += c * hr[i]; }
            sink(sl, sr); frac += step; }
        frac -= 1.0;
    }
private:
    double step = 1, frac = 0; int pos = 0; float hist[8 * kHalf] = {}; std::vector<float> table;
};
}
