#pragma once
#include "drive.hpp"
#include <dsp/fft.hpp>
#include <algorithm>
#include <cmath>

namespace afterform {
// Shared by all voices. Build only on wave changes, never on pitch changes.
// Zero-padding keeps at least 16 samples per highest partial for cubic lookup.
struct Playback {
    static constexpr int limits[] = {128, 96, 64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2, 1};
    static constexpr int count = sizeof(limits) / sizeof(int);
    static constexpr int size(int h) {
        int n = 32;
        while (n < 16 * h)
            n *= 2;
        return n;
    }
    static constexpr int offset(int level) {
        int n = 0;
        for (int i = 0; i < level; i++)
            n += size(limits[i]);
        return n;
    }
    struct Plans {
        rack::dsp::RealFFT fft[7] = {32, 64, 128, 256, 512, 1024, 2048};
        Plans() = default;
        Plans(const Plans&) = delete;
        Plans& operator=(const Plans&) = delete;
    };
    struct Band {
        int index = 0;
        float blend = 0;
        explicit Band(float step) {
            // Completely remove each band before its top partial reaches Nyquist.
            step = std::abs(step);
            while (index + 1 < count && limits[index] * step >= .48f)
                ++index;
            if (index + 1 < count) {
                float start = index ? .48f / limits[index - 1] : .35f / limits[0];
                blend = std::clamp((step - start) / (.48f / limits[index] - start), 0.f, 1.f);
                blend *= blend * (3 - 2 * blend);
            }
        }
    };
    struct Bank {
        alignas(16) float samples[8192]{};
        void build(Plans& plans, const Wave& wave) {
            static_assert(offset(count) <= 8192);
            alignas(16) Wave input = wave;
            alignas(16) float bins[4096]{};
            plans.fft[3].rfft(input.data(), bins);
            // The source Nyquist bin becomes a conjugate pair on upsampling.
            bins[N] = .5f * bins[1];
            bins[1] = 0;
            for (int i = 0; i <= N; i++)
                bins[i] /= N;
            int last = N / 2;
            for (int i = 0; i < count; i++) {
                int h = limits[i];
                std::fill(bins + 2 * (h + 1), bins + 2 * (last + 1), 0.f);
                int plan = 0;
                while ((32 << plan) < size(h))
                    ++plan;
                plans.fft[plan].irfft(bins, samples + offset(i));
                last = h;
            }
        }
        float at(int level, float phase) const {
            int n = size(limits[level]);
            const float* w = samples + offset(level);
            float pos = phase * n;
            int i = int(pos);
            float x = pos - i;
            float a = w[(i - 1) & (n - 1)], b = w[i & (n - 1)], c = w[(i + 1) & (n - 1)],
                  d = w[(i + 2) & (n - 1)];
            return b + .5f * x * ((c - a) + x * ((2 * a - 5 * b + 4 * c - d) + x * (3 * (b - c) + d - a)));
        }
        float read(const Band& band, float phase) const {
            float a = at(band.index, phase);
            return band.blend > 0 ? lerp(a, at(band.index + 1, phase), band.blend) : a;
        }
    };
    Bank banks[2];
    int current = 0;
    bool valid = false, moving = false;
    void update(Plans& plans, const Wave& wave, bool changed) {
        moving = valid && changed;
        if (!valid || changed) {
            current ^= 1;
            banks[current].build(plans, wave);
            valid = true;
        }
    }
    float read(const Band& band, float phase, float t) const {
        float value = banks[current].read(band, phase);
        return moving ? lerp(banks[current ^ 1].read(band, phase), value, t) : value;
    }
};
} // namespace afterform
