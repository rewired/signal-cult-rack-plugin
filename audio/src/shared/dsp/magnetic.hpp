#pragma once
#include <algorithm>
#include <cmath>

namespace sc::dsp {
// Scalar play operator with finite domain response time. The pinned
// coordinate holds at rest. The moving component relaxes toward it.
struct MagneticMemory {
    double pinned = 0, moving = 0;
    double advance(double field, double radius, double response) noexcept {
        pinned = std::clamp(pinned, field - radius, field + radius);
        moving += response * (pinned - moving);
        return moving;
    }
    static double response(double rate, double seconds) noexcept {
        return -std::expm1(-1. / (rate * seconds));
    }
};

// Inverse B-H model. Positive winding loss on the ascending branch.
// Two coercivities give distinct small and large excursion loops.
struct TransformerCore {
    MagneticMemory soft, hard;
    double loss(double flux, double rate) noexcept {
        const double a = soft.advance(flux, .012, MagneticMemory::response(rate, .00007));
        const double b = hard.advance(flux, .065, MagneticMemory::response(rate, .00032));
        return .32 * (flux - a) + .16 * (flux - b);
    }
};
} // namespace sc::dsp
