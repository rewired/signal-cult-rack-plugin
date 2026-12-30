#include "../src/tubes/ecc83.hpp"
#include <cassert>
#include <cstdio>

using namespace tubes;
int main() {
    auto current = ECC83::plate;
    double gm = (current(250, -1.99) - current(250, -2.01)) / .02;
    double rp = 2 / (current(251, -2) - current(249, -2));
    printf("250 V, -2 V: %.4f mA, %.3f mS, %.2f kOhm\n", current(250,-2)*1000, gm*1000, rp/1000);
    assert(std::abs(current(250,-2) - .0012) < .00002);
    assert(std::abs(gm - .0016) < .0001 && std::abs(rp - 62500) < 3000);
    for (double rate : {88200., 96000., 192000., 384000.}) {
        ECC83Circuit stage;
        auto dc = stage.process({}, 0., rate);
        assert(dc.tube.valid && std::abs(dc.audio) < 1e-8);
        double power = 0, gridMax = 0;
        int failures = 0;
        for (int i = 0; i < 50000; ++i) {
            double t = 6.28318530718 * 1000 * i / rate;
            ECC83Circuit::Settings s;
            if (i >= 20000)
                s = {225 + 75*std::sin(.03*i), -2 + 2*std::sin(.02*i), 61e3 + 39e3*std::cos(.07*i)};
            auto a = stage.process(s, (i < 20000 ? .1 : 7.2)*std::sin(t), rate);
            failures += !a.tube.valid;
            gridMax = std::max(gridMax, a.tube.current.grid);
            assert(std::isfinite(a.audio) && std::abs(a.audio) < 350);
            if (i >= 10000 && i < 20000)
                power += a.audio*a.audio;
        }
        double gain = std::sqrt(power / 50.);
        printf("%.0f Hz: idle %.3f mA, gain %.2f, peak grid %.2f uA, failures %d\n",
               rate, dc.tube.current.plate*1000, gain, gridMax*1e6, failures);
        assert(gain > 45 && gain < 75 && gridMax > 10e-6 && failures == 0);
    }
}
