#include "../../src/hertz/voice.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace hertz;
    assert(rangeIndex(3, 1) == fullRange && rangeIndex(fullRange, -1) == 3);
    for (int a = 0; a <= fullRange; ++a)
        for (int b = 0; b <= fullRange; ++b) {
            assert(bandAt(packBands(a, b), 0) == a);
            assert(bandAt(packBands(a, b), 1) == b);
        }
    for (int band = 0; band <= fullRange; ++band) {
        for (int i = -24; i <= 24; ++i) {
            double hz = tuneHz(band, i);
            assert(std::abs(tunePosition(band, hz) - i) < 1e-5);
            assert(std::abs(tuneHz(band, i, 1.) / hz - 2.) < 1e-6);
            if (band != fullRange)
                assert(std::abs(hz / centers[band] - std::exp2(i / 12.)) < 1e-6);
        }
    }
    assert(std::abs(tuneHz(fullRange, -24) - .01) < 1e-9);
    assert(std::abs(tuneHz(fullRange, 24) - 20000.) < 1e-6);
    for (int rate : {44100, 48000, 96000})
        assert(std::abs(limitedHz(fullRange, tuneHz(fullRange, 24), rate) - 20000.) < 1e-6);
    for (int stage = Direct; stage < StageCount; ++stage) {
        OutputBank<2> pair{}, solo{};
        float difference = 0;
        for (int i = 0; i < 2048; ++i) {
            float a[] = {float(std::sin(i * .013)), .4f}, b[] = {0.f, .4f};
            pair.prepare(stage, .9f, 1. / 48000);
            solo.prepare(stage, .9f, 1. / 48000);
            pair.process(a);
            solo.process(b);
            assert(std::isfinite(a[0]) && std::isfinite(a[1]));
            difference += std::abs(a[1] - b[1]);
        }
        assert(stage >= Iron ? difference > 1 : difference == 0);
        for (int i = 0; i < 260; ++i)
            pair.prepare(Direct, 0, 1. / 48000);
        float dry[] = {.5f, -.8f};
        pair.process(dry);
        assert(!pair.enabled && dry[0] == .5f && dry[1] == -.8f);
    }
    hertz::Filter kernel;
    for (int i = 0; i < 4; ++i) {
        assert(hertz::rangeIndex(2, i - 2) == i);
        hertz::Voice<false> single{};
        hertz::Voice<true> pair{};
        hertz::Controls c;
        c.morph[0] = i / 3.f;
        c.morph[1] = (3 - i) / 3.f;
        c.frequency[1] = c.frequency[0];
        float a[6]{}, b[6]{};
        for (int j = 0; j < 5000; ++j) {
            single.process(c, 1. / 48000, kernel, a);
            pair.process(c, 1. / 48000, kernel, b);
            if (j > 2000) {
                assert(std::abs(a[5] - a[i]) < .003f);
                assert(std::abs(a[5] - b[0]) < .003f);
                assert(std::abs(a[3-i] - b[1]) < .003f);
            }
        }
    }
    for (int rate : {44100, 48000, 96000}) {
        hertz::Voice<false> single{};
        hertz::Voice<true> pair{};
        hertz::Controls c;
        float a[6]{}, b[6]{};
        int cycles[4]{};
        for (int i = -rate / 2; i < rate; ++i) {
            float prev[] = {a[0], a[4], b[0], b[1]};
            single.process(c, 1. / rate, kernel, a);
            pair.process(c, 1. / rate, kernel, b);
            float now[] = {a[0], a[4], b[0], b[1]};
            if (i >= 0)
                for (int j = 0; j < 4; ++j)
                    cycles[j] += prev[j] < 0 && now[j] >= 0;
            assert(std::abs(b[2] + b[3] - b[0]) < 1e-5);
            assert(std::abs(b[2] - b[3] - b[1]) < 1e-5);
        }
        std::printf("%d Hz: SIN %d SUB %d A %d B %d\n", rate, cycles[0], cycles[1], cycles[2], cycles[3]);
        assert(cycles[0] == 220 && cycles[1] == 110 && cycles[2] == 220 && cycles[3] == 221);
        assert(pair.lock == 0);
        c.pull = 2;
        for (int i = 0; i < rate; ++i)
            pair.process(c, 1. / rate, kernel, b);
        assert(pair.lock > .99f);
        c.sync = true;
        c.fm[0] = -440;
        single.process(c, 1. / rate, kernel, a);
        assert(std::abs(single.osc[0].phase - (1 - 220. / rate)) < 1e-8);
        c.soft = true;
        single.process(c, 1. / rate, kernel, a);
        assert(single.osc[0].direction == -1);
        c.sync = false;
        c.ba = c.ab = 2;
        for (int i = 0; i < 10000; ++i) {
            c.phase = float(std::sin(i * .15));
            single.process(c, 1. / rate, kernel, a);
            pair.process(c, 1. / rate, kernel, b);
            for (int j = 0; j < 6; ++j)
                assert(std::isfinite(a[j]) && std::isfinite(b[j]));
        }
    }
}
