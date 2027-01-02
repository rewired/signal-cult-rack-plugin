#include "../../src/hertz/voice.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace hertz;
constexpr int rate = 48000;

template <bool dual> void render(int preset, int stage, float drive, FILE *file) {
    Voice<dual> voice{};
    Controls controls;
    controls.stage = stage;
    controls.drive = drive;
    controls.frequency[0] = preset == 0 ? 110 : preset == 2 ? 55 : 220;
    controls.frequency[1] = preset == 2 ? 330 : 221;
    Filter filter;
    float out[6]{};
    std::vector<float> samples(rate * 2);
    for (int i = -rate; i < int(samples.size()); ++i) {
        voice.process(controls, 1. / rate, filter, out);
        if (i >= 0)
            samples[i] = out[preset == 0 ? 0 : preset == 2 ? 1 : 2];
    }
    if (std::fwrite(samples.data(), sizeof(float), samples.size(), file) != samples.size())
        std::abort();
}

int main(int argc, char **argv) {
    FILE *file = argc == 2 ? std::fopen(argv[1], "wb") : nullptr;
    if (!file)
        return 1;
    for (int preset = 0; preset < 4; ++preset)
        for (float drive : {.35f, .85f})
            for (int stage = Direct; stage < StageCount; ++stage)
                (preset < 2 ? render<false> : render<true>)(preset, stage, drive, file);
    return std::fclose(file);
}
