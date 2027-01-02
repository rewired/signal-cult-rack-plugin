#pragma once
#include "../shared/dsp/tape_cell.hpp"
#include "../shared/dsp/wdf.hpp"
#include <array>

namespace afterform {
enum DriveModel { Original, Tape, Iron, Wdf, WdfAA, Hybrid, ModelCount };
constexpr int N = 256;
using Wave = std::array<float, N>;

inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

// The write head scans one period per string update. Tape domains stay at
// their phase positions. The transformer and diode circuit travel with the
// head, carrying their state through the seam. No state is shared by modules.
struct WriteHead {
    std::array<sc::dsp::tape::Magnetization, N> cells{};
    sc::dsp::TransformerCore core;
    sc::dsp::wdf::Clipper diode;
    double flux = 0;
    Wave previous{}, target{};
    int active = -1;
    float fade = 1;

    // Normalized magnetic branch, not a tube amplifier. Integrate the
    // winding voltage with leakage, cubic saturation and dynamic core loss.
    float iron(float x, float rate) {
        double drop = flux * (.16 + 1.8 * flux * flux) + core.loss(flux, rate);
        double voltage = x - drop;
        flux = std::clamp(flux + (2. * 3.141592653589793 * 125. / rate) * voltage, -1.6, 1.6);
        return float(voltage);
    }
    void write(const Wave& a, const Wave& b, float mix, float drive, float memory, int model,
               float tickRate) {
        if (model != active) {
            previous = target;
            fade = active < 0 ? 1.f : 0.f;
            active = model;
            cells = {};
            core = {};
            flux = 0;
            diode = {};
        }
        const float rate = tickRate * N;
        const bool tapeOn = model == Tape || model == Hybrid;
        const float response =
            tapeOn ? float(sc::dsp::MagneticMemory::response(tickRate, .002 + .078 * memory * memory)) : 0.f;
        const float gain = 1.f + 3.f * drive;
        const float wet = drive * (2.f - drive);
        float mean = 0;
        for (int i = 0; i < N; i++) {
            float rest = lerp(a[i], b[i], mix);
            if (model == Original) {
                target[i] = rest * (1 + 4 * drive) / (1 + 4 * drive * std::abs(rest));
                continue;
            }
            float x = rest;
            if (tapeOn) {
                cells[i].blend = 1;
                x = cells[i].magnetize(x * gain, response);
            }
            if (model == Iron || model == Hybrid)
                x = iron(x * gain, rate) / gain;
            if (model == Wdf || model == WdfAA || model == Hybrid)
                x = 1.48f * float(diode.process(x * gain, rate, model == Wdf ? 0. : 1.));
            target[i] = lerp(rest, x, wet);
            mean += target[i];
        }
        // Reject rectification without introducing a playback filter.
        mean = model == Original || drive == 0 ? 0 : mean / N;
        fade = std::min(1.f, fade + 1.f / (.016f * tickRate));
        for (int i = 0; i < N; i++) {
            target[i] -= mean;
            if (fade < 1)
                target[i] = lerp(previous[i], target[i], fade);
        }
    }
};
} // namespace afterform
