#pragma once
#include <algorithm>
#include <cmath>

namespace sc::dsp::wdf {
// Voltage waves a=v+Ri, b=v-Ri. Adapted port stores R and outgoing b.
// Require positive finite component values, sample rates and turns ratios.
struct Port {
    double r, b;
};
inline Port resistor(double r, double source = 0) noexcept {
    return {r, source};
}
template <int sign> struct Reactive {
    double b = 0;
    Port port(double value, double rate) const noexcept {
        return {sign > 0 ? .5 / (value * rate) : 2 * value * rate, b};
    }
    void accept(double a) noexcept { b = sign * a; }
};
using Capacitor = Reactive<1>;
using Inductor = Reactive<-1>;

struct Pair {
    double left, right;
};
struct Junction {
    Port left, right;
    Port parallel() const noexcept {
        double g = 1 / (left.r + right.r);
        return {left.r * right.r * g, (left.b * right.r + right.b * left.r) * g};
    }
    Pair splitParallel(double a) const noexcept {
        double twiceV = a + parallel().b;
        return {twiceV - left.b, twiceV - right.b};
    }
    Port series() const noexcept { return {left.r + right.r, left.b + right.b}; }
    Pair splitSeries(double a) const noexcept {
        Port p = series();
        double twiceI = (a - p.b) / p.r;
        return {left.b + left.r * twiceI, right.b + right.r * twiceI};
    }
};
struct IdealTransformer {
    double turns;
    Port primary(Port secondary) const noexcept { return {secondary.r * turns * turns, secondary.b * turns}; }
    double secondaryIncident(double a) const noexcept { return a / turns; }
};

// Antiparallel piecewise-linear diodes. Each conducting branch contributes
// (|v|-knee)/onR amperes. Solve a=v+Ri analytically on each interval.
struct Diodes {
    double knee = .55, onR = 120;
    double voltage(double a, double r) const noexcept {
        double excess = std::max(0., std::abs(a) - knee);
        return a - std::copysign(excess * (r / (r + onR)), a);
    }
    double primitive(double a, double r) const noexcept {
        double excess = std::max(0., std::abs(a) - knee);
        return .5 * (a * a - excess * excess * (r / (r + onR)));
    }
};
struct Adaa {
    double last = 0;
    bool ready = false;
    double process(double a, double r, const Diodes& d) noexcept {
        double old = ready ? last : a;
        ready = true;
        last = a;
        return std::abs(a - old) < 1e-6 ? d.voltage(.5 * (a + old), r)
                                        : (d.primitive(a, r) - d.primitive(old, r)) / (a - old);
    }
};

// 2.2 kOhm source, 2.2 nF shunt and diode pair. ADAA observes
// the solved voltage only. No extra delay in capacitor feedback.
struct Clipper {
    Capacitor cap;
    Adaa average;
    Diodes diodes;
    double process(double x, double rate, double adaa) noexcept {
        Junction j{resistor(2200, x), cap.port(2.2e-9, rate)};
        Port p = j.parallel();
        double v = diodes.voltage(p.b, p.r);
        cap.accept(j.splitParallel(2 * v - p.b).right);
        double filtered = average.process(p.b, p.r, diodes);
        return v + adaa * (filtered - v);
    }
};
} // namespace sc::dsp::wdf
