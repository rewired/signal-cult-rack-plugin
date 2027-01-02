#include "../src/afterform/engine.hpp"
#include <cassert>
#include <limits>
using namespace afterform;
int main() {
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
