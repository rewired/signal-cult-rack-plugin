#pragma once
#include <array>
#include <algorithm>
#include <cmath>

namespace afterform {
constexpr int N = 256;
using Wave = std::array<float, N>;
inline float clean(float x) {
    return std::isfinite(x) ? std::clamp(x, -20.f, 20.f) : 0.f;
}
inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}
inline float read(const Wave& w, float phase) {
    float p = (phase - std::floor(phase)) * N;
    int i = int(p);
    return lerp(w[i & (N - 1)], w[(i + 1) & (N - 1)], p - i);
}
enum Mode { Single, Live, Accumulate };
// One writer per input. The closing edge is also sample zero of the next cycle.
struct Recorder {
    static constexpr int limit = 131072;
    std::array<float, limit> samples{};
    Wave wave{};
    int length = -1, edges = 0, period = 0;
    bool armed = false, valid = false, overflow = false;
    void restart() {
        length = -1;
        edges = 0;
        armed = false;
        overflow = false;
    }
    void push(float sample, bool edge, int cycles, int mode, float memory, bool freeze, bool capture) {
        if (capture)
            armed = true;
        if (edge) {
            if (length < 0 || ++edges >= cycles) {
                if (length >= 4 && !freeze && (mode != Single || armed)) {
                    float weight = mode == Accumulate && valid && !armed ? 1.f - .995f * memory : 1.f;
                    float mean = 0;
                    for (int i = 0; i < N; i++) {
                        float pos = float(length) * i / N;
                        int k = int(pos);
                        float v = lerp(samples[k], samples[(k + 1) % length], pos - k);
                        wave[i] = lerp(wave[i], v, weight);
                        mean += wave[i];
                    }
                    for (auto& x : wave)
                        x -= mean / N;
                    valid = true;
                    period = length;
                    armed = false;
                    overflow = false;
                }
                length = edges = 0;
            }
        }
        if (length == limit) {
            restart();
            overflow = true;
        }
        if (length >= 0)
            samples[length++] = std::clamp(clean(sample) * .2f, -1.f, 1.f);
    }
};
// A damped periodic string with a moving rest shape. Fixed 500 Hz simulation,
// crossfaded on playback so a capture cannot step the audio output.
struct String {
    Wave shape{}, prior{}, velocity{};
    void advance(const Wave& a, const Wave& b, float mix, float drive, float memory, float spring,
                 float tension, float spread, float impulse) {
        prior = shape;
        for (int i = 0; i < N; i++) {
            float rest = lerp(a[i], b[i], mix);
            float target = rest * (1 + 4 * drive) / (1 + 4 * drive * std::abs(rest));
            float lap = prior[(i + 1) % N] + prior[(i + N - 1) % N] - 2 * prior[i];
            float kick = impulse * ((i >= 36 && i < 44) ? 1.f : (i >= 44 && i < 52) ? -1.f : 0.f);
            float v = velocity[i] * (.52f + .46f * memory) + (.005f + .16f * spring) * (target - prior[i]) +
                      .22f * tension * lap + kick;
            shape[i] = std::clamp(prior[i] + v + .13f * spread * lap, -1.3f, 1.3f);
            velocity[i] = std::abs(shape[i]) >= 1.3f ? 0.f : v;
        }
    }
};
} // namespace afterform
