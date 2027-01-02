#pragma once
#include "voice.hpp"

namespace hertz {
constexpr double rateOctaves = 10.965784284662087;
inline double motionRate(double position) {
    return .01 * std::exp2(std::clamp(position, 0., 1.) * rateOctaves);
}
inline float motionPosition(double hz) {
    return float(std::log2(std::clamp(hz, .01, 20.) * 100.) / rateOctaves);
}
struct ClockPeriod {
    double elapsed = 0, period = 0;
    bool started = false;
    void process(double dt, bool connected, bool tick) {
        if (!connected) {
            *this = {};
            return;
        }
        elapsed += dt;
        if (tick) {
            if (started && elapsed >= .001)
                period = elapsed;
            started = true;
            elapsed = 0;
        }
    }
};
struct MotionControls {
    double hz[2] = {1., 1.1};
    float shape[2]{}, width[2] = {.5f, .5f}, phase[2]{}, level[2] = {1, 1};
    float sympathy = 0, skew = .5f;
    bool anti = false, reset = false;
};

inline float motionWave(double phase, float shape, float width, float skew) {
    double p = wrap(phase);
    double t = p < skew ? .5 * p / skew : .5 + .5 * (p - skew) / (1. - skew);
    const float waves[] = {float(std::sin(tau * t)), float(1 - 4 * std::abs(wrap(t + .25) - .5)),
                           float(2 * t - 1), p < width ? 1.f : -1.f};
    float pos = 3 * shape;
    int i = std::min(int(pos), 2);
    return waves[i] + (pos - i) * (waves[i + 1] - waves[i]);
}

template <bool Dual> struct Pendulum {
    double phase[2]{};
    float lock = 0;
    double pulse = 0;
    void process(const MotionControls &c, double dt, float *out) {
        double speed[] = {c.hz[0], c.hz[1]};
        if constexpr (Dual) {
            // Shortest signed phase error in turns. The linear restoring force
            // also escapes a perfectly opposed starting position after a mode change.
            double error = wrap(phase[1] - phase[0] - (c.anti ? .5 : 0.) + .5) - .5;
            double pull = 4. * std::min(speed[0], speed[1]) * c.sympathy * c.sympathy * error;
            speed[0] = std::clamp(speed[0] + pull, .01, 20.);
            speed[1] = std::clamp(speed[1] - pull, .01, 20.);
            bool synced = c.sympathy > 0 && std::abs(speed[0] - speed[1]) < .001;
            lock += float(dt * 12) * (float(synced) - lock);
        }
        for (int j = 0; j < (Dual ? 2 : 1); ++j) {
            double next = phase[j] + dt * speed[j];
            phase[j] = c.reset ? (j && c.anti ? .5 : 0.) : wrap(next);
            double p = wrap(phase[j] + c.phase[j]);
            float v = motionWave(p, c.shape[j], c.width[j], c.skew);
            out[j] = 5 * c.level[j] * v;
            if constexpr (Dual) {
                out[2+j] = 5 * c.level[j] * (1 + v);
                out[4+j] = p < c.width[j] ? 10 : 0;
            } else {
                out[1] = 5 * c.level[0] * (1 + v);
                out[2] = -out[0];
                out[3] = 5 * c.level[0] * motionWave(p + .25, c.shape[0], c.width[0], c.skew);
                out[4] = p < c.width[0] ? 10 : 0;
                if (c.reset || next >= 1)
                    pulse = .001;
                out[5] = pulse > 0 ? 10 : 0;
                pulse = std::max(0., pulse - dt);
            }
        }
    }
};
} // namespace hertz
