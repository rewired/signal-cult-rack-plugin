#include "../../src/hertz/motion.hpp"
#include <cassert>
#include <cstdio>

static void checkMotion() {
    using namespace hertz;
    assert(motionRate(0) == .01 && std::abs(motionRate(1)-20) < 1e-10);
    Pendulum<true> pair;
    MotionControls c;
    float out[6]{};
    const double dt = 1./48000;
    auto run = [&] {
        for (int i=0; i<96000; ++i) {
            pair.process(c,dt,out);
            for (int j=0; j<6; ++j)
                assert(std::isfinite(out[j]) && out[j] >= (j<2 ? -5.001 : 0.) && out[j]<=10.001);
        }
    };
    run();
    assert(std::abs(wrap(pair.phase[1]-pair.phase[0])-.2)<1e-6);
    c.sympathy = 1;
    run();
    assert(pair.lock>.99 && std::abs(wrap(pair.phase[1]-pair.phase[0])-.0125)<1e-5);
    c.anti = true;
    run();
    assert(pair.lock>.99 && std::abs(wrap(pair.phase[1]-pair.phase[0])-.5125)<1e-5);
    c.reset = true;
    pair.process(c,dt,out);
    assert(pair.phase[0]==0 && pair.phase[1]==.5);
    c.reset = false;
    c.hz[1] = 1;
    c.anti = false;
    run();
    assert(std::abs(out[0]-out[1])<.001);
    c.anti = true;
    run();
    assert(std::abs(out[0]+out[1])<.001);
    Pendulum<false> single;
    c.hz[0] = .01;
    for (int i=0; i<2500; ++i)
        single.process(c,.01,out);
    assert(std::abs(out[0]-5)<.0001 && std::abs(out[1]-10)<.0001 && out[2]==-out[0]);
    ClockPeriod clk;
    for (int i=0; i<=24000; ++i)
        clk.process(dt,true,i%24000==0);
    assert(std::abs(clk.period-.5)<1e-9);
    clk.process(dt,false,false);
    assert(clk.period==0);
}

static void checkSubsonic(int rate) {
    using namespace hertz;
    Subsonic hp;
    float out[6]{};
    double energy[6]{};
    const int hz[] = {0, 5, 10, 20, 40, 1000};
    for (int i=-rate; i<rate; ++i) {
        for (int j=0; j<6; ++j)
            out[j] = float(std::cos(tau*hz[j]*i/rate));
        hp.process(out,1./rate);
        if (i>=0)
            for (int j=0; j<6; ++j)
                energy[j] += out[j]*out[j];
    }
    assert(energy[0]<1e-10);
    for (int j=1; j<6; ++j) {
        double expected = 1./(1.+std::pow(20./hz[j],8));
        assert(std::abs(energy[j]*2/rate-expected)<.00001);
    }
    // Measure the divider fundamental independently on SUB and MIX.
    Voice<false> voice{};
    Controls c;
    c.frequency[0] = 20;
    c.sub = 1;
    Filter filter;
    double re[2]{}, im[2]{};
    for (int i=-rate; i<rate; ++i) {
        voice.process(c,1./rate,filter,out);
        if (i>=0)
            for (int j=0; j<2; ++j) {
                re[j]+=out[4+j]*std::cos(tau*10*i/rate);
                im[j]+=out[4+j]*std::sin(tau*10*i/rate);
            }
    }
    for (int j=0; j<2; ++j) {
        double amplitude = 2*std::hypot(re[j],im[j])/rate;
        double db = 20*std::log10(amplitude/(40./tau/(j+1)));
        std::printf("%d Hz, 10 Hz component at %s: %.3f dB\n",rate,j ? "MIX" : "SUB",db);
        assert(db < -24 && db > -24.2);
    }
}

int main() {
    checkMotion();
    for (int rate : {44100,48000,96000})
        checkSubsonic(rate);
    using namespace hertz;
    for (double hz : {20., 55., 220., 221., 440., 20000.}) {
        float old = float(std::log2(hz / .01) * (48. / 20.931568569324174) - 24.);
        assert(std::abs(tuneHz(fullRange, dialPosition(old))/hz-1.)<2e-6);
        assert(std::abs(rawPitch(tunePosition(fullRange,hz))-old)<.00001);
    }
    assert(rangeIndex(3, 1) == 4 && rangeIndex(fullRange, -1) == fullRange);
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
                assert(std::abs(hz / centers[band] - std::exp2(i / 24.)) < 1e-6);
        }
    }
    assert(std::abs(tuneHz(fullRange, -24) - 20.) < 1e-9);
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
