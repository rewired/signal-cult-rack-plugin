#pragma once
#include "output_stage.hpp"
#include <array>
#include <cstdint>
#include <algorithm>
#include <cmath>
namespace hertz {
using std::tanh;
#include "core.hpp"
constexpr double tau = 6.283185307179586;
inline double wrap(double x) { return x - std::floor(x); }

// Same Blackman-windowed 8x decimator as the listening fixture. Construct off the audio thread.
struct Filter {
    float taps[193]{};
    Filter() {
        double sum = 0;
        for (int i = -96; i <= 96; ++i) {
            double x = i * .875 / 8 * tau * .5;
            double v = (i ? std::sin(x) / x : 1.) *
                       (.42 + .5 * std::cos(tau * i / 192) + .08 * std::cos(tau * i / 96));
            taps[i + 96] = float(v);
            sum += v;
        }
        for (auto &t : taps)
            t /= sum;
    }
};
constexpr double centers[] = {55, 110, 220, 440, 880, 1760, 3520, 7040};
constexpr int fullRange = 8;
constexpr double fullOctaves = 9.965784284662087; // log2(20000 / 20)
// Keep existing FULL pitch values and selector position 4. Trim the low end
// of the original logarithmic coordinate instead of reinterpreting saved Hz.
constexpr double pitchSpan = 48. * fullOctaves / 20.931568569324174;
constexpr float pitchMin = float(24. - pitchSpan);
constexpr int selectorOffset = 4;
inline float dialPosition(float raw) { return float((raw - pitchMin) * (48. / pitchSpan) - 24.); }
inline float rawPitch(float dial) { return float(pitchMin + (dial + 24.) * (pitchSpan / 48.)); }
inline int rangeIndex(float base, float volts) {
    // Voltage transposes by octaves, never changes the scale to FULL.
    return base >= fullRange - .5f ? fullRange :
           std::clamp(int(std::round(base + volts)), 0, fullRange - 1);
}
inline double tuneHz(int band, double tune, double octaves = 0.) {
    if (band == fullRange)
        return 20. * std::exp2((tune + 24.) * (fullOctaves / 48.) + octaves);
    return centers[band] * std::exp2(tune / 24. + octaves);
}
inline float tunePosition(int band, double hz) {
    return float(band == fullRange ? std::log2(hz / 20.) * (48. / fullOctaves) - 24.
                                   : 24. * std::log2(hz / centers[band]));
}
inline double limitedHz(int, double hz, double rate) {
    return std::clamp(hz, 20., std::min(.49 * rate, 20000.));
}
constexpr uint32_t packBands(int a, int b) { return a | (b << 4); }
constexpr int bandAt(uint32_t bands, int lane) { return (bands >> (4 * lane)) & 15; }

// Fourth-order Butterworth, bilinear transform with a prewarped 20 Hz corner.
struct Subsonic {
    struct Section {
        double g, a, b;
        void configure(double k, double damping) {
            g = 1. / (1. + damping * k + k * k);
            a = 2. * (k * k - 1.) * g;
            b = (1. - damping * k + k * k) * g;
        }
    } coeff[2]{};
    double state[6][2][2]{};
    double previousDt = 0;
    void process(float *out, double dt) {
        if (previousDt != dt) {
            previousDt = dt;
            double k = std::tan(tau * 10. * dt);
            coeff[0].configure(k, 1.847759065);
            coeff[1].configure(k, .765366865);
        }
        for (int i = 0; i < 6; ++i) {
            double x = out[i];
            for (int j = 0; j < 2; ++j) {
                auto &s = state[i][j];
                const auto &c = coeff[j];
                double y = c.g * x + s[0];
                s[0] = s[1] - 2. * c.g * x - c.a * y;
                s[1] = c.g * x - c.b * y;
                x = y;
            }
            out[i] = float(x);
        }
    }
};
struct Controls {
    double frequency[2] = {220, 221};
    float fm[2] = {};
    float morph[2]{}, width = .5f, phase = 0, drift = 0, sub = 0;
    float ab = 0, ba = 0, pull = 0, blend = .5f;
    int stage = Direct;
    float drive = .5f;
    bool sync = false, soft = false;
};
template <bool Dual> struct Voice {
    static constexpr int lanes = Dual ? 2 : 6;
    Hertz osc[2];
    OutputBank<lanes> output;
    Decimator filter[lanes];
    Subsonic subsonic;
    float stages[5]{}, last[2]{};
    double lfo = 0, slow = 0;
    bool low = false;
    float lock = 0;
    float previousPhase = 0, previousWave[2]{};
    static constexpr float character = .25f;
    float wave(const Controls &c, int i, int step) const {
        return 3.f * std::clamp(previousWave[i] + (c.morph[i] - previousWave[i]) * (step * .125f), 0.f, 1.f);
    }
    void process(const Controls &c, double dt, const Filter &kernel, float *out) {
        if (c.sync) {
            for (auto &o : osc) {
                if (c.soft)
                    o.direction = -o.direction;
                else {
                    o.phase = 0;
                    o.direction = 1;
                }
            }
            if (!c.soft)
                low = false;
        } else if (!c.soft) {
            osc[0].direction = osc[1].direction = 1;
        }
        lfo = wrap(lfo + dt * 1.17);
        slow = wrap(slow + dt * .31);
        const double drift = c.drift * (.64 * std::sin(tau * slow) + .36 * std::sin(tau * lfo));
        const double fa = c.frequency[0] * std::exp2(drift / 1200.) + c.fm[0];
        const double fb =
            Dual ? c.frequency[1] *
                           std::exp2((.5 * drift + .5 * c.drift * std::sin(tau * (lfo + .23))) / 1200.) +
                       c.fm[1]
                 : 0.;
        auto &a = osc[0];
        auto &b = osc[1];
        output.prepare(c.stage, c.drive, dt);
        for (int j = 1; j <= 8; ++j) {
            float taps[lanes];
            const double offset = previousPhase + (c.phase - previousPhase) * (j * .125);
            if constexpr (Dual) {
                // Simultaneous update: both sides use the previous sub-step.
                double k = .5 * c.pull * std::sin(tau * (b.phase - a.phase));
                a.advance((fa + k + c.ba * last[1] * c.frequency[0]) * dt * .125);
                b.advance((fb - k + c.ab * last[0] * c.frequency[1]) * dt * .125);
                last[0] = Hertz::transfer(float(a.phase), wave(c, 0, j), .5f, character, a.stage);
                last[1] =
                    Hertz::transfer(float(wrap(b.phase + offset)), wave(c, 1, j), .5f, character, b.stage);
                taps[0] = last[0];
                taps[1] = last[1];
            } else {
                double old = a.phase;
                a.advance(fa * dt * .125);
                if (std::abs(a.phase - old) > .5)
                    low = !low;
                const float p = float(wrap(a.phase + offset));
                for (int w = 0; w < 4; ++w)
                    taps[w] = Hertz::transfer(p, w, c.width, character, stages[w]);
                taps[5] = Hertz::transfer(p, wave(c, 0, j), c.width, character, stages[4]);
                taps[4] = low ? 1.f : -1.f;
            }
            output.process(taps);
            for (int i = 0; i < lanes; ++i)
                filter[i].push(taps[i]);
        }
        previousPhase = c.phase;
        previousWave[0] = c.morph[0];
        previousWave[1] = c.morph[1];
        for (int i = 0; i < lanes; ++i) {
            float v = filter[i].read(kernel.taps);
            out[i] = 5 * v;
        }
        if constexpr (Dual) {
            float d = out[0], e = out[1];
            out[2] = .5f * (d + e);
            out[3] = .5f * (d - e);
            out[4] = d * (1 - c.blend) + e * c.blend;
            out[5] = e * (1 - c.blend) + d * c.blend;
            float diff = float(std::abs((fa - fb) - c.pull * std::sin(tau * (a.phase - b.phase)) +
                                        c.ba * last[1] * c.frequency[0] - c.ab * last[0] * c.frequency[1]));
            lock += float(dt * 14) * ((c.pull > 0 && diff < .18f ? 1.f : 0.f) - lock);
        } else {
            out[5] = (out[5] + c.sub * out[4]) / (1 + c.sub);
        }
        subsonic.process(out, dt);
    }
};
} // namespace hertz
