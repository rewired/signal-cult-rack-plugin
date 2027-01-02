#pragma once
#include "engine.hpp"
#include <memory>

namespace afterform {
// Store one unpitched wave every five string ticks. Never write the mix back
// into the history. The same composite table feeds all polyphonic readers.
struct Ghosts {
    static constexpr int capacity = 1024, stride = 5;
    static constexpr float minAge = .05f, ageRange = 2.95f;
    std::unique_ptr<Wave[]> history{new Wave[capacity]{}};
    Wave wet{}, output{};
    int newest = 0, filled = 0, subTick = 0;
    float motion = 0;
    void clear() {
        newest = filled = subTick = 0;
        motion = 0;
        wet.fill(0);
        output.fill(0);
    }
    void advance(const Wave& shape, float tickRate, bool frozen, float mix, float age, float decay,
                 float drift) {
        if (!frozen) {
            if (filled)
                subTick = (subTick + 1) % stride;
            if (subTick == 0) {
                newest = (newest + 1) % capacity;
                history[newest] = shape;
                filled = std::min(capacity, filled + 1);
            }
            motion += 1.f / (9.f * tickRate);
            motion -= std::floor(motion);
        }
        output = shape;
        if (mix > 0) {
            wet.fill(0);
            float weight = 1, total = 0;
            float seconds = minAge + ageRange * age;
            // Each successive copy is one AGE older. DECAY sets the half-life
            // after the first copy, which stays audible even at zero decay.
            float ratio = decay > 0 ? std::exp2(-seconds / (6 * decay)) : 0;
            for (int tap = 1; tap <= 3; tap++) {
                float delay = (tap * seconds * tickRate - subTick) / stride;
                int whole = int(delay);
                if (whole >= filled)
                    break;
                const auto& a = history[(newest - whole + capacity) % capacity];
                const auto& b = history[(newest - whole - 1 + capacity) % capacity];
                float shift =
                    drift * (.045f + .025f * tap) * std::sin(6.283185307f * (motion * tap + .31f * tap));
                float pos = (1 + shift) * N;
                int offset = int(pos);
                float frac = pos - offset;
                float blend = whole + 1 < filled ? delay - whole : 0;
                float gain = weight * std::clamp((filled - delay) * .12f, 0.f, 1.f);
                for (int i = 0; i < N; i++) {
                    int j = (i + offset) % N, k = (j + 1) % N;
                    wet[i] += gain * lerp(lerp(a[j], a[k], frac), lerp(b[j], b[k], frac), blend);
                }
                total += gain;
                weight *= ratio;
                if (weight < 1e-5f)
                    break;
            }
            if (total > 0) {
                for (int i = 0; i < N; i++) {
                    wet[i] /= total;
                    output[i] = lerp(shape[i], wet[i], mix * std::min(1.f, total));
                }
            }
        }
    }
};
} // namespace afterform
