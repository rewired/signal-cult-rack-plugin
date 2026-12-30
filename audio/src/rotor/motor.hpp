#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rotor {
constexpr double tau = 6.283185307179586;
constexpr double maxRps = 125.;
enum Control {
    Pitch,
    Fine,
    Torque,
    Inertia,
    Drag,
    Load,
    Brake,
    Servo,
    Wobble,
    Wear,
    Flux,
    Shape,
    Blend,
    Body,
    Count
};
enum Tap { Mag, Opt, Comm, Housing, Mix, Rpm, Phase, Energy, Index, Taps };
constexpr unsigned allAudio = (1u << Rpm) - 1;
constexpr int bit(int n) {
    return 1 << n;
}

// Construct at library load, never on a sample-rate or voice change.
inline const auto sineTable = [] {
    std::array<float, 4097> lut{};
    for (int i = 0; i < 4096; i++)
        lut[i] = float(std::sin(i * tau / 4096));
    return lut;
}();
inline float sine(double turns) {
    double x = turns * 4096.;
    int i = int(x);
    int j = i & 4095;
    return sineTable[j] + float(x - i) * (sineTable[j + 1] - sineTable[j]);
}
struct Mode {
    double a = 0, b = 0, g = 0;
    void tune(double dt, double hz, double decay) {
        double r = std::exp(-dt / decay);
        a = r * std::cos(tau * hz * dt);
        b = r * std::sin(tau * hz * dt);
        g = 1 - r;
    }
};
// Quadrature states retain physical amplitude when the sample rate changes.
struct Resonance {
    double x = 0, y = 0;
    double tick(const Mode& m, double u) {
        double next = m.a * x - m.b * y + m.g * u;
        y = m.b * x + m.a * y;
        x = next;
        return x;
    }
};
enum class Design { Flux, Brush, Step, Flywheel, Turbine, Dynamo };
enum class Operation { Servo, Free, Coast };
struct Profile {
    const char* name;
    double inertia, torque, friction, fan, air, shellHz, bearingHz;
    double second, third, fifth;
};
// Periods refer to magnetic pickup cycles. Fan and contact geometry is fixed
// to the mechanical shaft and does not change with the POLES selector.
constexpr Profile profiles[] = {
    {"FLUX", 1, 1, 1, 7, 1, 537, 2280, .48, .28, .13},
    {"BRUSH", .68, .94, 1.35, 5, .65, 790, 3680, .68, .38, .26},
    {"STEP", .85, 1.08, 1.45, 12, .32, 1160, 2900, .09, .63, .36},
    {"FLYWHEEL", 3.4, 1.10, .36, 3, .48, 245, 1090, .32, .11, .04},
    {"TURBINE", 1.3, 1.12, .65, 17, 1.55, 1440, 3900, .12, .19, .31},
    {"DYNAMO", 1.48, 1.15, 1.2, 6, .58, 382, 1780, .16, .52, .24},
};
constexpr int designCount = sizeof(profiles) / sizeof(Profile);
struct Rate {
    double dt = 0, dc = 0, noiseScale = 0, transition = 0, massSlew = 0;
    int pulseSamples = 0;
    Mode shell[designCount], bearing[designCount];
    explicit Rate(double fs = 48000) {
        dt = 1 / fs;
        dc = -std::expm1(-tau * 7 * dt);
        noiseScale = std::sqrt(fs / 48000.);
        transition = dt / .003;
        massSlew = -std::expm1(-dt / .020);
        pulseSamples = std::max(1, int(fs * .001 + .5));
        for (int i = 0; i < designCount; i++) {
            shell[i].tune(dt, profiles[i].shellHz, .012);
            bearing[i].tune(dt, profiles[i].bearingHz, .004);
        }
    }
};
inline double knee(double x, double start, double width) {
    double d = std::abs(x) - start;
    return d <= 0 ? x : std::copysign(start + d * width / (width + d), x);
}
struct Motor {
    double rps = 0, shaft = 0, gear = 0, mass = 0;
    double out[Taps]{}, from[Rpm]{}, fade = 0;
    int pulse = 0, lastPoles = 0, lastBars = 0;
    double lastDuty = .5, receiver = 0;
    double opticalFrom = 0, opticalFade = 0;
    Design lastDesign = Design::Flux;
    Operation lastOp = Operation::Servo;
    bool armed = false, impactArmed = false, limited = false, stall = false;
    uint32_t seed = 1;
    Resonance shell, bearing;
    double dc = 0, mixOffset = 0, wind = 0, impact = 0, tail = 0;
    unsigned previousMask = 0;

    void transition() {
        for (int i = 0; i < Rpm; i++)
            from[i] = out[i];
        fade = 1;
    }
    void reset(uint32_t initialSeed) {
        double old[Rpm];
        for (int i = 0; i < Rpm; i++)
            old[i] = out[i];
        *this = Motor{};
        seed = initialSeed;
        for (int i = 0; i < Rpm; i++)
            from[i] = old[i];
        fade = 1;
    }
    void clearBody() {
        shell = {};
        bearing = {};
        dc = wind = impact = tail = 0;
    }
    // A marker must be left by at least half a turn before another event.
    // In particular, traveling backwards from zero is not an index hit.
    static bool advance(double& pos, double inc, bool& ready) {
        double old = pos;
        pos += inc;
        if (pos >= 1 || pos < 0) {
            pos += pos < 0 ? 1 : -1;
            bool hit = ready;
            ready = false;
            return hit;
        }
        if ((old < .5) != (pos < .5))
            ready = true;
        return false;
    }
    void tick(const Rate& rate, double target, bool run, const double* p, int poles = 8,
              unsigned mask = allAudio, Design design = Design::Flux, Operation op = Operation::Servo,
              double gapMm = 2., int bars = 8, double duty = .5, double receiverTurns = 0) {
        const int model = static_cast<int>(design);
        const auto& spec = profiles[model];
        if (lastDesign != design || lastOp != op) {
            if (lastPoles)
                transition();
            if (lastDesign != design)
                clearBody();
            lastDesign = design;
            lastOp = op;
        }
        const double dt = rate.dt;
        double travel = receiverTurns - receiver;
        receiver = receiverTurns;
        lastDuty = std::clamp(duty, .05, .95);
        if (lastBars != bars) {
            if (lastBars) {
                opticalFrom = out[Opt];
                opticalFade = opticalFade > 0 ? .8 : 1 - rate.transition;
            }
            lastBars = bars;
        }
        if (mask != previousMask || lastPoles != poles) {
            if (lastPoles && (poles != lastPoles || (mask & ~previousMask)))
                transition();
            if (!mask) {
                clearBody();
                std::fill_n(out, Rpm, 0.);
            }
            previousMask = mask;
            lastPoles = poles;
        }
        const double requested = target / poles;
        limited = run && std::abs(requested) > maxRps;
        const double goal = std::clamp(requested, -maxRps, maxRps);
        const double nextMass = spec.inertia * (.006 + .48 * p[Inertia] * p[Inertia]);
        // Add stationary mass inelastically. Detached mass takes its momentum with it.
        if (!mass || !rps)
            mass = nextMass;
        else if (mass != nextMass) {
            double old = mass;
            mass += rate.massSlew * (nextMass - mass);
            if (mass > old)
                rps *= old / mass;
        }
        const double imbalance = sine(shaft);
        const double fraction = std::abs(rps) / maxRps;
        const double electricalLoad = design == Design::Dynamo ? p[Load] * fraction : 0.;
        const double losses = design == Design::Turbine ? 85 * fraction * fraction : 160 * electricalLoad;
        const double resistance = spec.friction * (1 + 42.5 * p[Drag]) + 325 * p[Load] + losses;
        // A disabled servo actively brakes. FREE and COAST disconnect the drive.
        const double stop = (!run && op == Operation::Servo) ? (2 + 36 * p[Servo]) * std::abs(rps) : 0.;
        const double drag = resistance + 812.5 * p[Brake] + std::min(550., stop);
        const double force = 700 * spec.torque * p[Torque] * (1 - .18 * fraction);
        const double command = goal * (1 + .035 * p[Wobble] * imbalance);
        double drive = 0, detent = 0;
        if (design == Design::Step)
            detent = sine(24 * shaft);
        if (run) {
            if (op == Operation::Free) {
                // Voltage minus back EMF, without pitch feedback or load compensation.
                drive = force * std::clamp(command / maxRps - rps / maxRps, -1., 1.);
            } else {
                double control = (2 + 36 * p[Servo]) * (command - rps);
                drive = std::clamp(control + std::copysign(resistance, goal), -force, force);
            }
            if (design == Design::Step) {
                // Periodic reluctance torque vanishes at rest to avoid self-start.
                drive -= detent * std::min({force * .08, 14., std::abs(rps) * .85});
            }
            if (design == Design::Brush)
                drive *= 1 + .065 * sine(10 * shaft);
        }
        const double h = dt / mass;
        double freeSpeed = rps + h * drive;
        rps = std::copysign(std::clamp(std::abs(freeSpeed) - h * drag, 0., maxRps), freeSpeed);
        stall = run && rps == 0 && goal != 0;
        double inc = rps * dt;
        bool strike = advance(shaft, inc, impactArmed);
        if (advance(gear, inc / 128, armed))
            pulse = rate.pulseSamples;
        out[Index] = pulse ? 10 : 0;
        if (pulse)
            --pulse;
        out[Rpm] = rps * .08;
        out[Phase] = gear * 10 - 5;
        double e = mass * rps * rps;
        out[Energy] = 10 * e / (e + 62.5);
        if (!mask)
            return;

        const bool needBody = (mask & bit(Housing)) || ((mask & bit(Mix)) && p[Body] > 0);
        const double speed = std::abs(rps);
        if (!needBody && tail)
            clearBody();
        if (!speed && !tail && !fade && !opticalFade) {
            mixOffset = 0;
            std::fill_n(out, Rpm, 0.);
            return;
        }
        const double motion = std::min(1., speed / 2.25);
        const double frequency = speed * poles * dt;
        const double pickup = shaft * poles;

        double harmonics[9]{};
        double comm = 0;
        // Taper harmonics below Nyquist. A change of poles affects only the pickups.
        if (speed && (mask & (bit(Mag) | bit(Comm) | bit(Mix)))) {
            const double twiceCos = 2 * sine(pickup + .25);
            double prev = 0, current = sine(pickup);
            for (int i = 1; i <= 8; i++) {
                double s = current * std::clamp((.48 - frequency * i) * 16., 0., 1.);
                harmonics[i] = s;

                comm += s * (9 - i) / 24.;
                double next = twiceCos * current - prev;
                prev = current;
                current = next;
            }
        }
        double mag = harmonics[1] + p[Flux] * (spec.second * harmonics[2] + spec.third * harmonics[3] +
                                               spec.fifth * harmonics[5]);
        // Shape only harmonics already tapered below Nyquist.
        switch (design) {
        case Design::Brush:
            comm = .72 * comm + .24 * harmonics[4] + .16 * harmonics[7];
            break;
        case Design::Step:
            comm = .5 * harmonics[1] + .45 * harmonics[3] + .36 * harmonics[5] + .22 * harmonics[7];
            break;
        case Design::Flywheel:
            comm = .6 * harmonics[1] + .18 * harmonics[2];
            break;
        case Design::Turbine:
            comm = .5 * comm + .35 * harmonics[6];
            break;
        case Design::Dynamo:
            mag += electricalLoad * (.42 * harmonics[3] - .24 * harmonics[1]);
            comm = (.55 + .45 * electricalLoad) * comm + .23 * harmonics[3];
            break;
        default:
            break;
        }
        out[Mag] = 4 * motion * mag;
        // Independent optical track. A wider spot averages adjacent bars.
        // Gaussian-like attenuation c^(n*n) by recurrence, without per-partial pow().
        out[Opt] = 0;
        if (speed && (mask & (bit(Opt) | bit(Mix)))) {
            double spread = gapMm * bars / 160.;
            double c = 1 / (1 + spread * spread);
            double c2 = c * c, ratio = c * c2;
            double gain = c / (1 + .012 * gapMm * gapMm);
            // Adjacent bars are equivalent. A jump by one bar or across
            // the angle seam must not trigger a one-sample filter dropout.
            double shift = travel * bars;
            if (std::abs(shift) > .5)
                shift -= std::round(shift);
            double f = std::abs(inc * bars - shift);
            double opt = 0;
            // Center each mark on the positive peak of MAG. The DC-free
            // pulse series uses sin(pi*n*duty)/n times cos(n*(phase-pi/2)).
            // Both recurrences use the same fixed-size sine table.
            // Keep the table argument nonnegative even in reverse.
            double relative = shaft - receiver;
            if (relative < 0)
                relative += 1;
            double wave = sine(relative * bars), prev = 1, twiceWave = 2 * wave;
            double weight = sine(.5 * lastDuty), oldWeight = 0;
            double twiceCos = 2 * sine(.5 * lastDuty + .25);
            for (int i = 1; i <= 8 && f * i < .48; ++i) {
                double taper = std::min(1., (.48 - f * i) * 16.);
                opt += gain * taper * wave * weight * (i == 1 ? 1. : p[Shape] / i);
                gain *= ratio;
                ratio *= c2;
                double next = twiceWave * wave - prev;
                prev = wave;
                wave = next;
                next = twiceCos * weight - oldWeight;
                oldWeight = weight;
                weight = next;
            }
            out[Opt] = 4 * motion * opt;
        }
        if (opticalFade > 0) {
            out[Opt] += opticalFade * (opticalFrom - out[Opt]);
            opticalFade = std::max(0., opticalFade - rate.transition);
        }
        out[Comm] = 5 * motion * comm;
        out[Housing] = 0;
        if (needBody) {
            if (speed)
                tail = .38;
            else if ((tail -= dt) <= 0)
                clearBody();
            const double air = std::sqrt(speed / (speed + 43.75));
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            const double noise = (double(seed) / 2147483648. - 1.) * rate.noiseScale;
            const double k = dt * (800 + 12000 * air);
            wind += k / (1 + .5 * k) * (noise - wind);
            if (strike)
                impact = 1;
            // Smooth bipolar bearing impact with zero continuous-time area.
            double hit = impact * (1 - impact) * (2 * impact - 1) * 10;
            impact = std::max(0., impact - dt * 550.);
            const double fan = sine(spec.fan * shaft);
            const double blade = 2 * fan * sine(spec.fan * shaft + .25);
            const double wear = p[Wear];
            double mechanism = 0;
            if (design == Design::Brush) {
                double contact = .5 + .5 * sine(10 * shaft);
                mechanism = contact * contact * (.38 * noise + .32 * sine(30 * shaft));
            } else if (design == Design::Step) {
                mechanism = .65 * detent + .32 * sine(48 * shaft);
            } else if (design == Design::Turbine) {
                mechanism = air * air * (.7 * wind + .25 * blade);
            } else if (design == Design::Dynamo) {
                mechanism = (.13 + .55 * electricalLoad) * sine(12 * shaft);
            } else if (design == Design::Flywheel) {
                mechanism = .23 * sine(2 * shaft);
            }
            double excitation =
                motion * (spec.air * wind * (.12 + .55 * air) + mechanism + wear * (noise * .36 + hit * .85) +
                          sine(8 * shaft) * (.025 + .05 * std::abs(drive) / 700));
            double body = 4.2 * shell.tick(rate.shell[model], excitation) +
                          2.4 * bearing.tick(rate.bearing[model], excitation) +
                          motion * (.38 * mechanism + spec.air * air * (.24 * fan + .12 * blade) +
                                    (.08 + .32 * p[Wobble]) * imbalance + .14 * wear * wind);
            double raw = knee(5 * body, 3, 2);
            dc += rate.dc * (raw - dc);
            out[Housing] = raw - dc;
        }
        double dry = out[Mag] + p[Blend] * (out[Opt] - out[Mag]);
        // Block only the asymmetric residual of the soft limiter. The dry
        // waveform stays unfiltered, including slow optical signals.
        double input = dry + .8 * p[Body] * out[Housing];
        double mixed = knee(input, 7, 2.5);
        mixOffset += rate.dc * (mixed - input - mixOffset);
        if (std::abs(mixOffset) < 1.e-18)
            mixOffset = 0;
        out[Mix] = std::clamp(mixed - mixOffset, -9.9, 9.9);
        if (fade > 0) {
            for (int i = 0; i < Rpm; i++)
                out[i] += fade * (from[i] - out[i]);
            fade = std::max(0., fade - rate.transition);
        }
    }
};
} // namespace rotor
