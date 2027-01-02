#pragma once
#include "../shared/dsp/magnetic.hpp"
#include "../shared/dsp/wdf.hpp"
#include <algorithm>
#include <cmath>

namespace hertz {
enum Stage { Direct, Diode, Iron, Hybrid, StageCount };

// A leaky flux integrator models low-frequency loading. The two play operators
// set the phase-dependent loss. This is a designed response, not a measured core.
struct IronCore {
    sc::dsp::MagneticMemory soft, hard;
    double flux = 0.;
    float gain(double input, double level, double dt, double fast, double slow) {
        flux += (input * level - flux) * (950. * dt / (1. + 950. * dt));
        double loss = .32 * (flux - soft.advance(flux, .012, fast))
                    + .16 * (flux - hard.advance(flux, .065, slow));
        double field = flux - loss;
        return float(1. / std::sqrt(1. + field * field));
    }
};

template <int N> struct OutputBank {
    static constexpr int cores = N == 2 ? 1 : N;
    sc::dsp::wdf::Clipper diode[N];
    IronCore iron[cores], hybrid[cores];
    float weight[StageCount] = {1, 0, 0, 0};
    float drive = 0;
    double dt = 0, fast = 0, slow = 0;
    bool enabled = false;

    void prepare(int mode, float amount, double sampleTime) {
        if (mode == Direct && !enabled)
            return;
        if (dt != sampleTime / 8.) {
            dt = sampleTime / 8.;
            fast = sc::dsp::MagneticMemory::response(1. / dt, .00007);
            slow = sc::dsp::MagneticMemory::response(1. / dt, .00032);
        }
        // A 5 ms fade can reverse part way through a transition.
        float step = float(std::min(1., sampleTime * 200.));
        float sum = 0.f;
        for (int i = 0; i < StageCount; ++i) {
            if (i != mode) {
                weight[i] = std::max(0.f, weight[i] - step);
                sum += weight[i];
            }
        }
        weight[mode] = std::max(0.f, 1.f - sum);
        drive += std::clamp(amount - drive, -step, step);
        enabled = mode != Direct || sum > 0;
        if (!enabled)
            *this = {};
    }

    void process(float (&x)[N]) {
        if (!enabled)
            return;
        const double push = .5 + 2.5 * drive * drive;
        // Static trims keep the 110 Hz reference close without an AGC envelope.
        const double compensation = 1. / (.5 + drive * (.85 - .5 * drive));
        const float makeup = 1.f + .55f * drive * drive;
        const double level = .15 + 3.85 * drive * drive;
        float clipped[N]{};
        if (weight[Diode] || weight[Hybrid])
            for (int i = 0; i < N; ++i)
                clipped[i] = float(diode[i].process(x[i] * push, 1. / dt, 1.) * compensation);
        // Dual windings share gain modulation only. No audio is summed into
        // the other channel. Feedback and phase locking use the pre-stage taps.
        for (int j = 0; j < cores; ++j) {
            auto load = [j](const float *v) {
                if constexpr (N == 2)
                    return .5f * (v[0] + v[1]);
                return v[j];
            };
            float g = weight[Iron] ? iron[j].gain(load(x), level, dt, fast, slow) : 1.f;
            float h = weight[Hybrid] ? hybrid[j].gain(load(clipped), level, dt, fast, slow) : 1.f;
            for (int i = j; i < N; i += cores) {
                x[i] = x[i] * (weight[Direct] + weight[Iron] * g * makeup)
                     + clipped[i] * (weight[Diode] + weight[Hybrid] * h * makeup);
            }
        }
    }
};
} // namespace hertz
