#pragma once
#include "../shared/dsp/wdf.hpp"
#include "oxo/Filter.hpp"
#include "exotic.hpp"

namespace cult {
using namespace oxo::s2;
enum Control { TYPE, CUT, RES, DRIVE, SHAPE, DETAIL, MIX, COUNT };
struct Setting {
    FilterSlotSettings p;
    double cutoff = 76, mix = 1, c=.5, d=.5;
    bool held = true, patched = false, right = false;
    int diodeInput = 0;
};

struct Channel {
    sc::dsp::wdf::Clipper clipper;
    double sampleRate = 48000;
    double clipMix = 0, aaMix = 0;
    VoiceFilter classic;
    FilterModel other;
    Exotic exotic;
    int mode = -1;
    bool previousGate = false;
    Channel() { prepare(48000); }
    void setFreezePhase(int phase) { exotic.setFreezePhase(phase); }
    void prepare(double rate) {
        sampleRate = rate;
        classic.Prepare(rate);
        other.Prepare(rate);
        exotic.prepare(rate);
        reset();
    }
    void reset() {
        clipper = {};
        classic.Reset();
        other.Reset();
        exotic.reset();
        mode = -1;
        previousGate = false;
    }
    double tick(double x, const Setting& s) {
        const bool high = s.patched && s.held;
        const bool rising = high && !previousGate;
        previousGate = high;
        return process(x, s, rising);
    }
    double process(double x, const Setting& s, bool rising, const Channel* shared = nullptr) {
        const auto& p = s.p;
        if (mode != p.mode) {
            mode = p.mode;
            clipper = {};
            clipMix = s.diodeInput ? 1 : 0;
            aaMix = s.diodeInput == 2 ? 1 : 0;
            classic.Reset();
            if(mode>=kFilterModeCount){exotic.reset(mode==Freeze||mode==SpectralGate);other.Reset();}
            else other.Select(mode);
        }
        double y;
        auto drive = [&] {
            if (mode != kClassicDiode || (!s.diodeInput && !clipMix))
                return FilterModel::Drive(x, p.drive);
            // Ramp live changes over 5 ms without resetting ladder feedback.
            const double step = 200. / sampleRate;
            if (!clipMix) {
                clipper = {};
                aaMix = s.diodeInput == 2 ? 1 : 0;
            }
            clipMix += std::clamp(double(s.diodeInput != 0) - clipMix, -step, step);
            aaMix += std::clamp(double(s.diodeInput == 2) - aaMix, -step, step);
            double wet = clipper.process(x * (1 + p.drive / 15.875), sampleRate, aaMix);
            if (clipMix == 1) return wet;
            double dry = FilterModel::Drive(x, p.drive);
            return dry + clipMix * (wet - dry);
        };
        if(mode>=kFilterModeCount){
            y=exotic.tick(x,s.cutoff,p,s.held,s.patched,rising,shared?&shared->exotic:nullptr,s.right,s.c,s.d);
        } else if (mode == kClassicDiode && shared) {
            y = classic.ProcessDiodeFrom(drive(), shared->classic);
        } else if (mode <= kClassicDiode) {
            classic.SetModulatedResonance(mode, s.cutoff, p.resonance);
            y = classic.Process(drive());
        } else {
            y = other.Process(x, s.cutoff, p, s.held,s.c);
        }
        if (!std::isfinite(y)) {
            reset();
            y = 0;
        }
        return x + s.mix * (y - x);
    }
};
}
