#include "../src/afterform/engine.hpp"
#include "../src/afterform/ghosts.hpp"
#include <cassert>
#include <limits>
using namespace afterform;
float distance(const Wave& a, const Wave& b) {
    float sum = 0;
    for (int i = 0; i < N; i++)
        sum += std::abs(a[i] - b[i]);
    return sum / N;
}
void driveModels() {
    Wave a{}, b{};
    for (int i = 0; i < N; i++) {
        a[i] = std::sin(6.283185307f * i / N);
        b[i] = std::sin(6.283185307f * 31 * i / N);
    }
    Wave results[ModelCount]{};
    for (int m = 0; m < ModelCount; m++) {
        WriteHead h;
        h.write(a, b, 0, 0, .8f, m, 500);
        assert(h.target == a);
        for (int j = 0; j < 90; j++)
            h.write(a, b, .2f, .77f, .8f, m, 500);
        results[m] = h.target;
        for (int n = 0; n < m; n++)
            assert(distance(results[n], results[m]) > .0001f);
        if (m == Original) {
            for (int i = 0; i < N; i++) {
                float x = lerp(a[i], b[i], .2f);
                assert(std::abs(h.target[i] - x * (1 + 4 * .77f) / (1 + 4 * .77f * std::abs(x))) < 1e-6f);
            }
        }
        if (m == Iron || m == Hybrid)
            assert(std::abs(h.core.soft.moving) > 1e-6);
        if (m == Tape || m == Hybrid)
            assert(std::abs(h.cells[N / 4].memory.moving) > .1);
        if (m >= Wdf)
            assert(h.diode.average.ready);
    }
    WriteHead fast, slow;
    for (int i = 0; i < 30; i++) {
        fast.write(a, b, 0, .9f, 0, Tape, 500);
        slow.write(a, b, 0, .9f, 1, Tape, 500);
    }
    fast.write(a, b, 1, .9f, 0, Tape, 500);
    slow.write(a, b, 1, .9f, 1, Tape, 500);
    assert(distance(fast.target, slow.target) > .04f);
    for (float rate : {44100.f, 48000.f, 96000.f, 192000.f}) {
        String st;
        float tick = rate / int(rate / 500);
        for (int j = 0; j < 900; j++) {
            st.advance(a, b, (j % 19) / 18.f, 1, 1, .02f, 1, .4f, j % 29 == 0 ? .5f : 0,
                       (j / 37) % ModelCount, tick);
            for (auto x : st.shape)
                assert(std::isfinite(x) && std::abs(x) <= 1.3f);
        }
    }
    WriteHead h;
    h.write(a, b, 0, 1, 1, Original, 500);
    Wave start = h.target;
    h.write(a, b, 0, 1, 1, WdfAA, 500);
    assert(h.fade == .125f && distance(h.target, start) < .1f);
    for (int i = 0; i < 7; i++)
        h.write(a, b, 0, 1, 1, WdfAA, 500);
    assert(h.fade == 1.f);
}
void ghostHistory() {
    Ghosts g;
    Wave wave{};
    for (int rate : {44100, 48000, 96000, 192000}) {
        g.clear();
        float tick = float(rate) / (rate / 500);
        // A time ramp makes interpolated historical positions observable.
        for (int i = 0; i < 6000; i++) {
            wave.fill(i / tick * .05f);
            g.advance(wave, tick, false, 0, 1, 1, 0);
            assert(g.output == wave);
        }
        float now = wave[0];
        g.advance(wave, tick, true, 1, 1, 0, 0);
        assert(std::abs(g.output[0] - (now - .15f)) < .00001f);
        g.advance(wave, tick, true, 1, 1, .5f, 0);
        // At three seconds per tap and a three-second half-life, weights are 4:2:1.
        assert(std::abs(g.output[0] - (now - .15f * 11 / 7)) < .00001f);
        Wave hold = g.output;
        for (int i = 0; i < 100; i++)
            g.advance(wave, tick, true, 1, 1, .5f, 0);
        assert(g.output == hold);
    }
    g.clear();
    for (int i = 0; i < N; i++)
        wave[i] = std::sin(6.283185307f * i / N);
    g.advance(wave, 500, false, 1, 1, 1, 1);
    assert(g.output == wave);
    for (int i = 0; i < 200; i++)
        g.advance(wave, 500, false, 1, 0, 0, 0);
    assert(distance(g.output, wave) < 1e-5f);
    g.advance(wave, 500, false, 1, 0, 0, 1);
    assert(distance(g.output, wave) > .02f);
    g.clear();
    g.advance(wave, 500, true, 1, 0, 1, 1);
    assert(g.output == wave);
}
int main() {
    ghostHistory();
    driveModels();
    Recorder r;
    auto feed = [&](int periods, int mode, float offset, bool frozen = false) {
        for (int i = 0; i < 64 * periods; i++)
            r.push(5 * std::sin((i % 64) * 6.283185307f / 64 + offset), i % 64 == 0, periods, mode, .75f,
                   frozen, false);
    };
    feed(2, Live, 0);
    assert(!r.valid);
    feed(2, Live, 0);
    assert(r.valid && r.period == 128);
    assert(std::abs(read(r.wave, .125f) - 1) < 1e-4);
    assert(std::abs(read(r.wave, .625f) - 1) < 1e-4);
    Wave saved = r.wave;
    feed(2, Live, 1, true);
    feed(2, Single, 1);
    assert(r.wave == saved);
    r.push(0, true, 2, Single, 0, false, true);
    assert(!r.armed && r.wave != saved);
    r.restart();
    feed(1, Live, 0);
    feed(1, Live, 3.14159265f);
    assert(r.period == 64);
    feed(1, Accumulate, 0);
    assert(r.wave[64] > .4f && r.wave[64] < .6f);
    for (int i = 0; i <= Recorder::limit; i++)
        r.push(1, false, 1, Live, 0, false, false);
    assert(r.overflow);
    assert(clean(std::numeric_limits<float>::quiet_NaN()) == 0);
    String body;
    for (int k = 0; k < 2000; k++) {
        body.advance(r.wave, saved, .5, 1, 1, 1, 1, 1, k % 20 == 0 ? .5f : 0);
        for (float x : body.shape)
            assert(std::isfinite(x) && std::abs(x) <= 1.3f);
    }
    assert(body.shape != Wave{});
}
