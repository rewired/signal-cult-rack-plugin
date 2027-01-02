#include "../src/filtercult/channel.hpp"
#include "../src/tape/engine.hpp"
#include "../src/tubes/power.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <vector>

constexpr double tau = 6.283185307179586;
using namespace sc::dsp::wdf;

void components() {
    Junction j{resistor(200, 3), resistor(100, 0)};
    assert(std::abs(j.parallel().b - 1) < 1e-12);
    auto a = j.splitParallel(1);
    assert(std::abs(a.left + 1) < 1e-12 && std::abs(a.right - 2) < 1e-12);
    auto s = j.splitSeries(6);
    assert(s.left == 5 && s.right == 1);
    Inductor l;
    l.accept(3);
    IdealTransformer t{2};
    auto p = t.primary(l.port(.01, 48000));
    assert(p.r == 3840 && p.b == -6 && t.secondaryIncident(6) == 3);
    Diodes d;
    for (int i = -1000; i <= 1000; i++) {
        double x = i * .01, v = d.voltage(x, 1000);
        double current = std::copysign(std::max(0., std::abs(v) - d.knee) / d.onR, v);
        assert(std::abs(x - v - current * 1000) < 1e-12);
    }
    Adaa aa;
    assert(aa.process(-1, 500, d) == d.voltage(-1, 500));
    assert(aa.process(1, 500, d) == 0 && aa.process(1, 500, d) == d.voltage(1, 500));
    sc::dsp::TransformerCore core;
    for (int i = 0; i < 2000; ++i)
        core.loss(.3, 48000);
    for (int i = 0; i < 2000; ++i)
        core.loss(0, 48000);
    assert(core.loss(0, 48000) < -.01);
    core = {};
    assert(core.loss(0, 48000) == 0);
}

// Above fs/6 all odd harmonics of this sine fold. Remove the fundamental
// by orthogonal projection over an integer number of cycles.
double fold(int rate, bool aa) {
    Clipper clip;
    double ss = 0, re = 0, im = 0;
    for (int i = -rate; i < rate; i++) {
        double phase = tau * 9973 * i / rate;
        double y = clip.process(3 * std::sin(phase), rate, aa);
        if (i < 0)
            continue;
        ss += y * y;
        re += y * std::cos(phase);
        im += y * std::sin(phase);
    }
    return 10 * std::log10(ss * rate / (2 * (re * re + im * im)) - 1);
}

void stress(int rate) {
    using namespace tubes::power;
    for (int type = 0; type < Types; ++type)
        for (bool push : {false, true}) {
            Stage st;
            st.opt.type = type;
            st.opt.push = push;
            st.opt.hysteresis = true;
            auto r = st.opt.rating();
            for (int i = 0; i < rate / 4; i++) {
                double x = i < rate / 8 ? 2 * r.peak * std::sin(tau * 43 * i / rate) : 0;
                auto y = st.process({r.plate, -r.bias, r.load}, x, rate);
                assert(std::isfinite(y.audio) && std::abs(y.audio) < 2 * r.plate);
            }
        }
    cult::Channel ch;
    ch.prepare(rate);
    cult::Setting cfg{};
    cfg.p.mode = cult::kClassicDiode;
    cfg.p.drive = 127;
    cfg.p.resonance = 127;
    tape::Magnet tape;
    for (int i = 0; i < rate; i++) {
        double x = 3 * std::sin(.56 * i);
        cfg.diodeInput = (i / 3000) % 3;
        cfg.cutoff = (i % 1000) * .127;
        double y = ch.tick(x, cfg);
        assert(std::isfinite(y) && std::abs(y) < 100 && ch.mode == cfg.p.mode);
        assert(std::abs(tape.write(x, 50.26548f / rate, (i / 4000) % 2, rate)) < 2);
    }
}

template <class Process>
void bench(const char* name, const std::vector<double>& x, Process process, bool save) {
    std::vector<float> out(x.size());
    auto start = std::chrono::steady_clock::now();
    for (size_t i = 0; i < x.size(); i++)
        out[i] = float(process(x[i]));
    double ns =
        std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / x.size();
    double ss = 0;
    for (float y : out)
        ss += y * y;
    assert(std::isfinite(ss) && ss > 1);
    std::printf("%s %.2f ns/sample RMS %.6f\n", name, ns, std::sqrt(ss / x.size()));
    if (save) {
        std::ofstream file(std::string(name) + ".f32", std::ios::binary);
        file.write(reinterpret_cast<const char*>(out.data()), out.size() * sizeof(float));
        assert(file.good());
    }
}

int main(int argc, char**) {
    components();
    for (int rate : {44100, 48000, 96000, 192000}) {
        stress(rate);
        if (rate <= 48000) {
            double raw = fold(rate, false), aa = fold(rate, true);
            std::printf("%d Hz alias dBc %.2f -> %.2f\n", rate, raw, aa);
            assert(aa < raw - 3);
        }
    }
    constexpr int rate = 48000;
    std::vector<double> x(4 * rate);
    for (size_t i = 0; i < x.size(); ++i) {
        double t = double(i) / rate;
        double env = std::min(1., t * 100) * std::min(1., (4 - t) * 100);
        x[i] = env * (t < 2 ? std::sin(tau * 49 * t) * (.12 + .88 * std::exp(-8 * std::fmod(t, .5)))
                            : .78 * std::sin(tau * (110 * (t - 2) + 1800 * (t - 2) * (t - 2))) +
                                  .18 * std::sin(tau * 997 * t));
    }
    for (int mode = 0; mode < 3; mode++) {
        if (mode < 2) {
            tubes::power::Stage st;
            st.opt.hysteresis = mode;
            auto r = st.opt.rating();
            bench(
                mode ? "iron-b" : "iron-a", x,
                [&](double v) {
                    return st.process({r.plate, -r.bias, r.load}, v * r.peak * 1.6, rate).audio / r.plate;
                },
                argc > 1);
            tape::Magnet m;
            bench(
                mode ? "tape-b" : "tape-a", x,
                [&](double v) { return m.write(3 * v, 50.26548f / rate, mode, rate); }, argc > 1);
        }
        cult::Channel ch;
        cult::Setting cfg{};
        cfg.p.mode = cult::kClassicDiode;
        cfg.p.drive = 90;
        cfg.p.resonance = 32;
        cfg.cutoff = 121;
        cfg.diodeInput = mode;
        bench(
            mode == 0   ? "lpdl-a"
            : mode == 1 ? "lpdl-b"
                        : "lpdl-c",
            x, [&](double v) { return ch.tick(v, cfg); }, argc > 1);
    }
}
