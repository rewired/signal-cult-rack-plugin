#pragma once
#include "magnetic.hpp"

namespace sc::dsp::tape {
// Reversible magnetization plus a pinned component relaxing with field
// travel (not elapsed time). Use the exact exponential for a locally
// linear equilibrium curve. At a held field the domains keep their state.
struct Domains {
    float h = 0, equilibrium = 0, pinned = 0;
    float advance(float field) {
        float target = std::tanh(field);
        float travel = std::abs(field - h) / .12f;
        float decay = std::exp(-travel);
        float slope = travel < .001f ? 1 - .5f * travel : (1 - decay) / travel;
        pinned = target + decay * (pinned - equilibrium) - slope * (target - equilibrium);
        equilibrium = target;
        h = field;
        return .72f * target + .28f * pinned;
    }
};

struct Magnetization {
    Domains domains;
    sc::dsp::MagneticMemory memory;
    float blend = 0;
    float magnetize(float x, float response) {
        float base = domains.advance(x);
        if (blend == 0) {
            memory = {};
            return base;
        }
        // Keep the established reversible response and add a slow pinned population.
        float lag = float(memory.advance(domains.equilibrium, .055, response));
        return base + blend * .25f * (lag - domains.equilibrium);
    }
};
} // namespace sc::dsp::tape
