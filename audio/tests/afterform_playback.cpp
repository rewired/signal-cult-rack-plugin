#include "../src/afterform/engine.hpp"
#include "../src/afterform/playback.hpp"
#include <cassert>
#include <cstdio>

using namespace afterform;

// Use coherent frequencies so that leakage from real partials cannot mask aliases.
constexpr int length = 4096;
double residual(const float* samples, int fundamental) {
    double total = 0, wanted = 0;
    for (int i = 0; i < length; i++)
        total += double(samples[i]) * samples[i];
    for (int bin = fundamental; bin < length / 2; bin += fundamental) {
        double re = 0, im = 0;
        for (int i = 0; i < length; i++) {
            double angle = 6.283185307179586 * bin * i / length;
            re += samples[i] * std::cos(angle);
            im += samples[i] * std::sin(angle);
        }
        wanted += 2 * (re * re + im * im) / length;
    }
    assert(wanted > length * .1);
    return 10 * std::log10(std::max(1e-14, (total - wanted) / wanted));
}
int main() {
    Playback::Plans plans;
    Playback reader;
    Wave saw{};
    for (int i = 0; i < N; i++)
        saw[i] = (2.f * i + 1 - N) / N;
    reader.update(plans, saw, true);
    for (int i = 0; i < N; i++)
        assert(std::abs(reader.read(Playback::Band(.001f), float(i) / N, 1) - saw[i]) < 1e-5f);
    for (int bin : {83, 173, 347, 811, 1733}) {
        float before[length], after[length];
        float step = float(bin) / length;
        for (int i = 0; i < length; i++) {
            float phase = float((bin * i) % length) / length;
            before[i] = afterform::read(saw, phase);
            after[i] = reader.read(Playback::Band(step), phase, 1);
        }
        double raw = residual(before, bin), filtered = residual(after, bin);
        std::printf("%.2f Hz at 48 kHz: %.1f -> %.1f dB\n", step * 48000, raw, filtered);
        assert(filtered < -60 && filtered < raw - 40);
    }
    for (int h : Playback::limits) {
        if (h == 1)
            continue;
        float edge = .48f / h;
        for (int i = 0; i < N; i++) {
            float p = float(i) / N;
            float a = reader.read(Playback::Band(edge * .99999f), p, 1);
            float b = reader.read(Playback::Band(edge * 1.00001f), p, 1);
            assert(std::abs(a - b) < 1e-5f);
        }
    }
    Wave sine{};
    for (int i = 0; i < N; i++)
        sine[i] = std::sin(6.283185307179586 * i / N);
    reader.update(plans, sine, true);
    for (int rate : {44100, 48000, 96000, 192000}) {
        for (int note = 0; note < 128; note++) {
            Playback::Band band(440.f * std::exp2((note - 69) / 12.f) / rate);
            for (int i = 0; i < N; i++) {
                float p = float(i) / N;
                assert(std::abs(reader.read(band, p, 1) - sine[i]) < .0002f);
                assert(std::abs(reader.read(band, p, .5f) - lerp(reader.read(band, p, 0), sine[i], .5f)) <
                       .0002f);
            }
        }
    }
    reader.update(plans, sine, false);
    assert(!reader.moving);
}
