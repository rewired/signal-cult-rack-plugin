// Native reference and Rack minimum-phase impulse generator. Build with build.py.
#include <cstdio>
#include <dsp/minblep.hpp>
#include <dsp/filter.hpp>
using namespace rack;
using rack::math::clamp;
#include "build/reference.hpp"

#undef fopen
int main(int argc, char** argv) {
    VoltageControlledOscillator<16,16,float_4> osc;
    osc.channels = 1;
    osc.analog = true;
    FILE* impulse = fopen("build/impulse.bin","wb");
    if (!impulse) return 1;
    fwrite(osc.sinMinBlep.impulse, sizeof(float), 513, impulse);
    fclose(impulse);
    if (argc < 2) return 0;
    FILE* out = fopen("build/expected.bin","wb");
    if (!out) return 1;
    for (int n=0; n<48000; ++n) {
        osc.freq = float((n*13)%4300);
        osc.setPulseWidth(.1f + float(n%800)*.001f);
        osc.syncEnabled = n>=16000;
        osc.soft = n>=32000;
        osc.process(1.f/48000, float(n%307)-150.5f);
        float y[] = {osc.sin()[0],osc.tri()[0],osc.saw()[0],osc.sqr()[0]};
        fwrite(y,sizeof(float),4,out);
    }
    fclose(out);
}

