#include "../shared/plugin.hpp"
#include <sc/ui.hpp>
#include <sc/laboratory.hpp>
#include "motion.hpp"
namespace hertz {
using namespace rack;
using namespace sc::ui;
using namespace sc::ui::laboratory;
struct Trace {
    std::atomic<float> data[64]{};
    std::atomic<int> head{0};
    float wait = 0;
    Trace() {
        for (auto &x : data)
            x.store(0, std::memory_order_relaxed);
    }
    void sample(float v, float hz, float rate) {
        const float interval = std::max(1.f, rate / (32 * hz));
        wait = std::min(wait, interval);
        if (--wait > 0)
            return;
        wait += interval;
        int pos = head.load(std::memory_order_relaxed);
        data[pos].store(v, std::memory_order_relaxed);
        head.store((pos + 1) % 64, std::memory_order_release);
    }
};
template <bool D> struct Oscillator final : sc::ModuleBase {
    static constexpr int count = D ? 10 : 8, ins = D ? 13 : 9, soft = 2 * count, all = soft + 1;
    // Append controls so existing cables, automation and Influence IDs are stable.
    static constexpr int range = all + 1, shapeA = D ? range + 2 : 3, end = range + (D ? 4 : 1);
    static constexpr int drive = 2 * end - range, stage = drive + 2;
    std::atomic<uint32_t> bands{packBands(fullRange, fullRange)};
    struct Pitch : engine::ParamQuantity {
        int band() { return rangeIndex(module->params[range + paramId].getValue()+selectorOffset, 0); }
        float getDisplayValue() override { return float(tuneHz(band(), dialPosition(getValue()))); }
        void setDisplayValue(float hz) override {
            if (hz > 0)
                setValue(rawPitch(tunePosition(band(), hz)));
        }
    };
    static const char *inputName(int i) {
        static const char *names[] = {"V/OCT", "FINE", "FM", "PM", "PWM", "SYNC", "SHAPE", "OCT", "DRIVE"};
        static const char *pair[] = {"V/OCT A", "V/OCT B", "FINE A",  "FINE B",  "FM A",  "FM B",
                                     "PULL",    "SYNC",    "SHAPE A", "SHAPE B", "OCT A", "OCT B", "DRIVE"};
        return D ? pair[i] : names[i];
    }
    static const char *outputName(int i) {
        static const char *names[] = {"SIN", "TRI", "SAW", "PULSE", "SUB", "MIX"};
        static const char *pair[] = {"A", "B", "SUM", "DIFF", "L", "R"};
        return D ? pair[i] : names[i];
    }
    static int port(int i) {
        if (i == drive)
            return ins - 1;
        if (i >= range) {
            if constexpr (D)
                return i >= shapeA ? 8 + i - shapeA : 10 + i - range;
            return 7;
        }
        static const int single[] = {0, 1, 2, 6, 4, 3, -1, -1};
        static const int pair[] = {0, 1, -1, 6, -1, -1, -1, -1, 2, 3};
        return D ? pair[i] : single[i];
    }
    static int influence(int i) {
        if (i == drive)
            return drive + 1;
        // Keep one Influence slot per base parameter across both models.
        return i >= range ? end + i - range : count + i;
    }
    Voice<D> voices[16];
    sc::SchmittGate gates[16];
    Filter filter;
    Trace trace[2];

    int active = 0;
    Oscillator() {
        setDefaultAccent(sc::ProductId::Audio);
        hasSelectableAccent = true;
        config(stage + 1, ins, 6, D ? 1 : 0);
        configParam(drive, 0, 1, .5f, "Output drive", " %", 0, 100);
        configParam(influence(drive), -1, 1, 1, "Drive influence", " %", 0, 100);
        configSwitch(stage, Direct, Hybrid, Direct, "Output stage", {"Direct", "Diode", "Iron", "Hybrid"})
            ->randomizeEnabled = false;
        if constexpr (D)
            configLight(0, "Phase lock");
        auto tune = [&](int i, const char *name, float v) {
            configParam<Pitch>(i, pitchMin, 24, rawPitch(tunePosition(fullRange, v)), name, " Hz");
        };
        auto fine = [&](int i, const char *name) { configParam(i, -100, 100, 0, name, " ct"); };
        tune(0, D ? "Tune A" : "Tune", 220);
        if constexpr (D) {
            tune(1, "Tune B", 221);
            fine(8, "Fine A");
            fine(9, "Fine B");
            configParam(2, 0, 2, 0, "A to B FM", " %", 0, 100);
            configParam(3, 0, 20, 0, "Phase pull", " Hz");
            configParam(4, 0, 2, 0, "B to A FM", " %", 0, 100);
            configParam(5, -.5f, .5f, 0, "B phase", "°", 0, 360);
            configParam(7, 0, 1, .18f, "Stereo crossfeed", " %", 0, 100);
        } else {
            fine(1, "Fine");
            configParam(2, 0, 1200, 261.6256f, "Through-zero FM sensitivity", " Hz/V");
            configParam(3, 0, 1, 0, "Shape (SIN / TRI / SAW / PULSE)", " %", 0, 100);
            configParam(4, .01f, .99f, .5f, "Pulse width", " %", 0, 100);
            configParam(5, -.5f, .5f, 0, "Phase", "°", 0, 360);
            configParam(7, 0, 1, 0, "Sub in mix", " %", 0, 100);
        }
        for (int j = 0; j < (D ? 2 : 1); ++j) {
            std::string suffix = D ? (j ? " B" : " A") : "";
            configSwitch(range + j, -selectorOffset, fullRange-selectorOffset, fullRange-selectorOffset, "Octave" + suffix,
                         {"-2", "-1", "0", "+1", "+2", "+3", "+4", "+5", "FULL"});
            if constexpr (D)
                configParam(shapeA + j, 0, 1, 0, "Shape" + suffix + " (SIN / TRI / SAW / PULSE)", " %", 0,
                            100);
        }
        for (int i = range; i < end; ++i)
            configParam(influence(i), -1, 1, 1, getParamQuantity(i)->name + " influence", " %", 0, 100);
        configParam(6, 0, 15, 0, "Drift", " ct");
        for (int i = 0; i < count; ++i) {
            if (port(i) < 0)
                continue;
            configParam(influence(i), -1, 1, 1, getParamQuantity(i)->name + " influence", " %", 0, 100);
        }
        configSwitch(soft, 0, 1, 0, "Sync", {"Hard", "Soft"})->randomizeEnabled = false;
        CvVoiceDisplay::configure(*this, all);
        for (int i = 0; i < ins; ++i)
            configInput(i, inputName(i));
        for (int i = 0; i < 6; ++i)
            configOutput(i, outputName(i));
    }
    void onReset(const ResetEvent &e) override {
        sc::ModuleBase::onReset(e);
        active = 0;
    }
    float volts(int i, int ch) {
        if (D && i == 1 && !inputs[1].isConnected())
            i = 0;
        float v = inputs[i].getPolyVoltage(ch);
        return std::isfinite(v) ? math::clamp(v, -12.f, 12.f) : 0.f;
    }
    float depth(int i) { return params[influence(i)].getValue(); }
    float value(int i, int ch) {
        float v = params[i].getValue();
        int jack = port(i);
        if (jack < 0)
            return v;
        float cv = volts(jack, ch) * depth(i);
        if (i >= range && i < range + (D ? 2 : 1))
            return rangeIndex(v+selectorOffset, cv)-selectorOffset;
        if (i == 0 || (D && i == 1))
            return v + cv * (int(value(range + i, ch))+selectorOffset == fullRange ? float(pitchSpan / fullOctaves) : float(pitchSpan / 2.));
        if (!D && i == 2)
            return v * cv;
        if (i == (D ? 8 : 1) || (D && i == 9))
            return math::clamp(v + 20 * cv, -100.f, 100.f);
        if (!D && i == 5)
            return v + cv * .1f;
        auto *q = getParamQuantity(i);
        return math::clamp(v + cv * .1f * (q->maxValue - q->minValue), q->minValue, q->maxValue);
    }
    void process(const ProcessArgs &args) override {
        int channels = 1;
        for (auto &input : inputs)
            channels = std::max(channels, input.getChannels());
        for (int ch = active; ch < channels; ++ch) {
            voices[ch] = {};
            gates[ch].reset();
        }
        active = channels;
        for (auto &o : outputs)
            o.setChannels(channels);
        for (int ch = 0; ch < channels; ++ch) {
            Controls c;
            c.stage = std::clamp(int(std::round(params[stage].getValue())), int(Direct), int(Hybrid));
            c.drive = value(drive, ch);
            int bandA = int(value(range, ch))+selectorOffset;
            int bandB = D ? int(value(range + 1, ch))+selectorOffset : 2;
            if (ch == 0)
                bands.store(packBands(bandA, bandB) | (uint32_t(c.stage) << 8), std::memory_order_relaxed);
            c.morph[0] = value(shapeA, ch);
            auto hz = [&](int i, int fine) {
                const int band = i ? bandB : bandA;
                double octaveCV = band == fullRange ? std::round(volts(port(range+i), ch) * depth(range+i)) : 0.;
                const double octaves = octaveCV + volts(i, ch) * depth(i) + value(fine, ch) / 1200.;
                return limitedHz(band, tuneHz(band, dialPosition(params[i].getValue()), octaves), args.sampleRate);
            };
            c.frequency[0] = hz(0, D ? 8 : 1);
            c.phase = value(5, ch);
            c.drift = value(6, ch);
            c.sync = gates[ch].process(volts(D ? 7 : 5, ch));
            c.soft = params[soft].getValue() > .5f;
            if constexpr (D) {
                c.morph[1] = value(shapeA + 1, ch);
                c.frequency[1] = hz(1, 9);
                c.ab = value(2, ch);
                c.ba = value(4, ch);
                c.pull = value(3, ch);
                c.blend = value(7, ch);
                for (int i = 0; i < 2; ++i)
                    c.fm[i] = volts(i + 4, ch) * dsp::FREQ_C4;
            } else {

                c.width = value(4, ch);
                c.fm[0] = value(2, ch);
                c.sub = value(7, ch);
            }
            float out[6];
            voices[ch].process(c, args.sampleTime, filter, out);
            for (int j = 0; j < 6; ++j)
                outputs[j].setVoltage(out[j], ch);
            if (!ch) {
                trace[0].sample(D ? out[0] : out[5], c.frequency[0], args.sampleRate);
                if constexpr (D) {
                    trace[1].sample(out[1], c.frequency[1], args.sampleRate);
                    lights[0].setBrightness(voices[ch].lock);
                }
            }
        }
    }
};
template <bool D> Vec inputPosition(int i) {
    if constexpr (D) {
        const int rows[] = {0, 0, 1, 1, 2, 2, 5, 5, 3, 3, 4, 4};
        if (i == 12)
            return {39.f, 328.f};
        return {23.f + 32 * (i % 2), 76.f + 42 * rows[i]};
    }
    // Indexed by permanent port ID, independent of the physical row order.
    static const Vec positions[] = {
        {23, 85},  {55, 85},  // V/OCT, FINE
        {23, 204}, {55, 204}, // FM, PM
        {55, 260}, {55, 141}, // PWM, SYNC
        {23, 260}, {23, 141}, // SHAPE, RANGE
        {39, 324},            // DRIVE
    };
    return positions[i];
}
inline Vec bankPosition(int i) {
    return {102.f + (i % 4) * 59.f, i < 4 ? 239.f : 310.f};
}
template <bool D> struct Face : widget::TransparentWidget {
    std::shared_ptr<window::Font> font;
    Oscillator<D> *source;
    explicit Face(Oscillator<D> *m) : source(m) {
        font = APP->window->loadFont(brandTitleFontPath(pluginInstance));
    }
    static const char *const *legends(int band) {
        static const char *const scale[][9] = {
            {"27.5", "32.7", "38.9", "46.2", "55", "65.4", "77.8", "92.5", "110"},
            {"55", "65.4", "77.8", "92.5", "110", "131", "156", "185", "220"},
            {"110", "131", "156", "185", "220", "262", "311", "370", "440"},
            {"220", "262", "311", "370", "440", "523", "622", "740", "880"},
            {"440", "523", "622", "740", "880", "1.05k", "1.24k", "1.48k", "1.76k"},
            {"880", "1.05k", "1.24k", "1.48k", "1.76k", "2.09k", "2.49k", "2.96k", "3.52k"},
            {"1.76k", "2.09k", "2.49k", "2.96k", "3.52k", "4.19k", "4.98k", "5.92k", "7.04k"},
            {"3.52k", "4.19k", "4.98k", "5.92k", "7.04k", "8.37k", "9.96k", "11.8k", "14.1k"},
            {"20", "47.4", "112", "267", "632", "1.5k", "3.56k", "8.43k", "20k"}};
        return scale[band];
    }
    void draw(const DrawArgs &args) override {
        NVGcontext *vg = args.vg;
        nvgFontFaceId(vg, (font ? font : APP->window->uiFont)->handle);
        auto ink = sc::panelGray(30, 239), sub = sc::panelGray(80, 185);
        auto pal = sc::surfacePalette();
        for (int i = 0; i < Oscillator<D>::ins; ++i)
            label(vg, inputPosition<D>(i).x, inputPosition<D>(i).y - 16, Oscillator<D>::inputName(i),
                  6.6f, ink, .05f);
        for (int i = 0; i < 6; ++i)
            label(vg, 333.5f, 63 + 48 * i, Oscillator<D>::outputName(i), 8, pal.outputInk);
        static const char *const namesRange[] = {"-2", "-1", "0", "+1", "+2", "+3", "+4", "+5", "FULL"};
        uint32_t bands = source ? source->bands.load(std::memory_order_relaxed) : packBands(fullRange, fullRange);
        for (int j = 0; j < (D ? 2 : 1); ++j) {
            int band = bandAt(bands, j);
            if constexpr (D) {
                float x = 130 + 118 * j;
                dial(vg, x, 101, 52, legends(band));
                label(vg, x - 42, 58, j ? "B" : "A", 9, ink);
                for (int k = -1; k <= 1; ++k)
                    ticks(vg, x + k * 39, 177, 16, k == -1 ? fullRange : 12, sub);
                label(vg, x - 39, 155, "OCT", 7, ink);
                label(vg, x - 39, 199, namesRange[band], 7, ink);
                label(vg, x, 199, "FINE", 7.5f, ink);
                label(vg, x + 39, 199, "SHAPE", 7.5f, ink);
            } else {
                dial(vg, 156, 127, 74, legends(band));
                ticks(vg, 271, 84, 23, 20, sub);
                ticks(vg, 271, 163, 23, fullRange, sub);
                label(vg, 271, 114, "FINE", 9, ink);
                label(vg, 271, 131, "OCT", 8, ink);
                label(vg, 271, 193, namesRange[band], 9, ink);
            }
        }
        line(vg, 76, 208, 304, 208, .65f, pal.divider);
        static const char *const stages[] = {"DIRECT", "DIODE", "IRON", "HYBRID"};
        const char *names[] = {"TZ FM", "SHAPE", "PULSE", "DRIVE", "PHASE", "DRIFT", "SUB"};
        const char *pair[] = {"A > B", "PULL", "B > A", "DRIVE", "PHASE", "DRIFT", "BLEND"};
        for (int i = 0; i < 8; ++i) {
            Vec p = bankPosition(i);
            ticks(vg, p.x, p.y, 22, i == 7 ? 3 : 20, sub);
            label(vg, p.x, p.y + 31, i == 7 ? stages[bands >> 8] : (D ? pair[i] : names[i]), 8, ink, .45f);
        }
    }
};
template <bool D> struct Motion final : sc::ModuleBase {
    static constexpr int lanes = D ? 2 : 1;
    // Each continuous control owns the matching CV input and a signed Influence.
    static constexpr int shape = lanes, width = 2*lanes, phase = 3*lanes, level = 4*lanes;
    static constexpr int coupling = 5*lanes, continuous = coupling+1, ratio = continuous*2;
    static constexpr int polarity = ratio+lanes, all = polarity + int(D), ins = continuous+2;
    static constexpr int clock = continuous, reset = clock+1;
    static int port(int i) { return i < continuous ? i : -1; }
    static int influence(int i) { return i + continuous; }

    static const char *inputName(int i) {
        static const char *single[] = {"RATE","SHAPE","PWM","PHASE","LEVEL","SKEW","CLK","RST"};
        static const char *pair[] = {"RATE A","RATE B","SHP A","SHP B","PWM A","PWM B",
                                     "PH A","PH B","LVL A","LVL B","SYMP","CLK","RST"};
        return D ? pair[i] : single[i];
    }
    static const char *outputName(int i) {
        static const char *single[] = {"BI","UNI","INV","90°","GATE","EOC"};
        static const char *pair[] = {"BI A","BI B","UNI A","UNI B","GAT A","GAT B"};
        return D ? pair[i] : single[i];
    }
    struct Rate : engine::ParamQuantity {
        float getDisplayValue() override { return float(motionRate(getValue())); }
        void setDisplayValue(float hz) override { setValue(motionPosition(hz)); }
        std::string getDisplayValueString() override {
            double hz = motionRate(getValue());
            return string::f("%.4g Hz (%.4g s)", hz, 1./hz);
        }
    };
    inline static const char *const ratios[] = {"/16","/8","/4","/2","x1","x2","x4","x8","x16"};
    std::atomic<uint32_t> bands{0x44};
    Trace trace[2];
    struct Channel {
        sc::SchmittGate clk, rst;
        ClockPeriod timer;
        Pendulum<D> voice;
    } channels[16];
    int active = 0;
    Motion() {
        setDefaultAccent(sc::ProductId::Audio);
        hasSelectableAccent = true;
        config(all+1, ins, 6, D ? 1 : 0);
        for (int j=0; j<lanes; ++j) {
            std::string s = D ? (j ? " B" : " A") : "";
            configParam<Rate>(j, 0, 1, motionPosition(j ? 1.1 : 1.), "Free rate"+s);
            configParam(shape+j, 0, 1, 0, "Shape"+s+" (SIN / TRI / SAW / PULSE)", " %", 0, 100);
            configParam(width+j, .01, .99, .5, "Pulse width"+s, " %", 0, 100);
            configParam(phase+j, -.5, .5, 0, "Phase offset"+s, "°", 0, 360);
            configParam(level+j, 0, 1, 1, "CV level"+s, " %", 0, 100);
            configSwitch(ratio+j, 0, 8, 4, "Clock ratio"+s, std::vector<std::string>(ratios, ratios+9));
        }
        if constexpr (D) {
            configParam(coupling, 0, 1, 0, "Sympathy", " %", 0, 100);
            configSwitch(polarity, 0, 1, 0, "Coupling target", {"In phase","Anti phase"});
            configLight(0, "Frequency lock");
        } else {
            configParam(coupling, .01, .99, .5, "Skew", " %", 0, 100);
        }
        for (int i=0; i<continuous; ++i) {
            configParam(influence(i), -1, 1, 1, getParamQuantity(i)->name+" influence", " %", 0, 100);
            configInput(i, getParamQuantity(i)->name + (i < lanes ? " (1 V/oct)" : " CV"));
        }
        configInput(clock, "External clock");
        configInput(reset, "Reset");
        CvVoiceDisplay::configure(*this, all);
        for (int j=0; j<6; ++j)
            configOutput(j, std::string(outputName(j)) + (j>=4 ? " 0/10 V" :
                         (D ? j>=2 : j==1) ? " 0 to 10 V" : " ±5 V"));
    }
    float volts(int i, int ch) {
        float v = inputs[i].getPolyVoltage(ch);
        return std::isfinite(v) ? std::clamp(v, -12.f, 12.f) : 0.f;
    }
    float depth(int i) { return params[influence(i)].getValue(); }
    float value(int i, int ch) {
        auto *q = getParamQuantity(i);
        float span = i < lanes ? float(1./rateOctaves) : .1f*(q->maxValue-q->minValue);
        return std::clamp(params[i].getValue()+volts(i,ch)*depth(i)*span, q->minValue, q->maxValue);
    }
    void onReset(const ResetEvent &e) override {
        sc::ModuleBase::onReset(e);
        active = 0;
    }
    void process(const ProcessArgs &args) override {
        int n = 1;
        for (auto &input : inputs)
            n = std::max(n, input.getChannels());
        for (int i=active; i<n; ++i)
            channels[i] = {};
        active = n;
        for (auto &o : outputs)
            o.setChannels(n);
        int a = int(std::round(params[ratio].getValue()));
        int b = D ? int(std::round(params[ratio+1].getValue())) : 4;
        bool anti = D && params[polarity].getValue() > .5f;
        for (int i=0; i<n; ++i) {
            auto &ch = channels[i];
            bool tick = ch.clk.process(volts(clock,i));
            bool acquiring = ch.timer.period == 0;
            ch.timer.process(args.sampleTime, inputs[clock].isConnected(), tick);
            MotionControls c;
            c.reset = ch.rst.process(volts(reset,i)) || (acquiring && ch.timer.period > 0);
            c.anti = anti;
            if constexpr (D)
                c.sympathy = value(coupling,i);
            else
                c.skew = value(coupling,i);
            for (int j=0; j<lanes; ++j) {
                c.hz[j] = ch.timer.period > 0 ?
                    std::clamp(std::ldexp(1./ch.timer.period, (j ? b : a)-4), .01, 20.) :
                    motionRate(value(j,i));
                c.shape[j] = value(shape+j,i);
                c.width[j] = value(width+j,i);
                c.phase[j] = value(phase+j,i);
                c.level[j] = value(level+j,i);
            }
            float out[6];
            ch.voice.process(c, args.sampleTime, out);
            for (int j=0; j<6; ++j)
                outputs[j].setVoltage(out[j], i);
            if (!i) {
                bands.store(a | (b<<4) | (int(anti)<<8) | (int(ch.timer.period>0)<<9), std::memory_order_relaxed);
                for (int j=0; j<lanes; ++j)
                    trace[j].sample(out[j], c.hz[j], args.sampleRate);
                if constexpr (D)
                    lights[0].setBrightness(ch.voice.lock);
            }
        }
    }
};

template <bool D> Vec motionPort(int i) {
    if constexpr (D) {
        if (i == 10)
            return {39, 324};
        if (i >= 11)
            return {i == 11 ? 23.f : 55.f, 282};
        return {23.f + 32*(i%2), 72.f + 42*(i/2)};
    }
    return {23.f + 32*(i%2), 91.f + 72*(i/2)};
}
template <bool D> Vec motionBank(int i) {
    if constexpr (D)
        return {113.f+76*(i%3), i<3 ? 239.f : 310.f};
    return {102.f+59*i, 270};
}
template <bool D> struct MotionFace : widget::TransparentWidget {
    using M = Motion<D>;
    M *source;
    std::shared_ptr<window::Font> font;
    explicit MotionFace(M *m) : source(m) {
        font = APP->window->loadFont(brandTitleFontPath(pluginInstance));
    }
    static const char *const *legends(int) {
        static const char *const scale[] = {".01",".026",".067",".17",".45","1.16","2.99","7.73","20"};
        return scale;
    }
    void draw(const DrawArgs &args) override {
        auto *vg = args.vg;
        nvgFontFaceId(vg, (font ? font : APP->window->uiFont)->handle);
        auto ink = sc::panelGray(30,239), sub = sc::panelGray(80,185);
        auto pal = sc::surfacePalette();
        for (int i=0; i<M::ins; ++i) {
            Vec p = motionPort<D>(i);
            label(vg,p.x,p.y-16,M::inputName(i),6.6f,ink,.05f);
        }
        for (int i=0; i<6; ++i)
            label(vg,333.5f,63+48*i,M::outputName(i),7.5f,pal.outputInk);
        uint32_t state = source ? source->bands.load(std::memory_order_relaxed) : 0x44;
        const char *mode = state & 512 ? "SYNC" : "Hz";
        if constexpr (D) {
            for (int j=0; j<2; ++j) {
                float x = 130+118*j;
                dial(vg,x,101,52,legends(0),false,true);
                label(vg,x-42,58,j ? "B" : "A",9,ink);
                label(vg,x+42,58,mode,6,ink);
                static const char *names[] = {"SHAPE","WIDTH","PHASE"};
                for (int k=0; k<3; ++k) {
                    ticks(vg,x+(k-1)*39,177,16,12,sub);
                    label(vg,x+(k-1)*39,199,names[k],7,ink);
                }
            }
        } else {
            dial(vg,156,127,74,legends(0),false,true);
            label(vg,93,61,mode,8,ink);
            ticks(vg,271,84,23,20,sub);
            ticks(vg,271,163,23,20,sub);
            label(vg,271,114,"SHAPE",9,ink);
            label(vg,271,193,"WIDTH",9,ink);
        }
        line(vg,76,208,304,208,.65f,pal.divider);
        const char *single[] = {"PHASE","LEVEL","SKEW",M::ratios[state&15]};
        const char *pair[] = {"LEVEL A","SYMPATHY","LEVEL B",M::ratios[state&15],
                              state&256 ? "ANTI" : "IN PHASE",M::ratios[(state>>4)&15]};
        for (int i=0; i<(D ? 6 : 4); ++i) {
            Vec p = motionBank<D>(i);
            ticks(vg,p.x,p.y,22,i<3 ? 20 : (i==4 ? 1 : 8),sub);
            if (i>=3 && i!=4) {
                std::string text = D ? (i==3 ? "CLK A " : "CLK B ") : "CLK ";
                text += D ? pair[i] : single[i];
                label(vg,p.x,p.y+31,text.c_str(),7.5f,ink,.25f);
            } else {
                label(vg,p.x,p.y+31,D ? pair[i] : single[i],8,ink,.35f);
            }
        }
    }
};

template <bool D, bool L = false> struct Panel : PanelBase {
    using M = std::conditional_t<L, Motion<D>, Oscillator<D>>;
    using F = std::conditional_t<L, MotionFace<D>, Face<D>>;
    explicit Panel(M *m) {
        setModule(m);
        initPanel(pluginInstance, "res/Hertz.svg", "res/Hertz-dark.svg", m);
        auto *chrome = new ThemeFramebuffer;
        chrome->box.size = box.size;
        addChild(chrome);
        if (m)
            chrome->revisionSource = &m->bands;
        auto *header = new LaboratoryBrand(
            pluginInstance, L ? (D ? "DOUBLE HUYGENS" : "HUYGENS") : (D ? "DOUBLE HERTZ" : "HERTZ"),
            L ? (D ? "DUAL LFO" : "LFO") : (D ? "DUAL VCO" : "VCO"),
            L ? (D ? "LABORATORY    /    COUPLED PENDULUMS" : "LABORATORY    /    CV OSCILLATOR") :
            D ? "LABORATORY    /    COUPLED OSCILLATORS" : "LABORATORY    /    PRECISION OSCILLATOR");
        header->box.size = box.size;
        addChild(header);
        auto inputCard = [chrome](float y, float height) {
            chrome->addChild(new SectionCard({8, y}, {62, height}, SectionCard::Kind::Input));
        };
        if constexpr (D || L) {
            inputCard(50, 297);
        } else {
            inputCard(50, 112);
            inputCard(169, 112);
            inputCard(288, 59);
        }
        chrome->addChild(new SectionCard({315, 50}, {37, 297}, SectionCard::Kind::Output));
        auto *face = new F(m);
        face->box.size = box.size;
        chrome->addChild(face);
        for (int j = 0; j < M::ins; ++j)
            addInput(createInputCentered<InputPort>(L ? motionPort<D>(j) : inputPosition<D>(j), m, j));
        for (int j = 0; j < 6; ++j)
            addOutput(createOutputCentered<OutputPort>({333.5f, 79.f + 48 * j}, m, j));
        for (int j = 0; j < (D ? 2 : 1); ++j) {
            float x = D ? 130 + 118 * j : 156, y = D ? 101 : 127, r = D ? 52 : 74;
            auto *pointer = new Needle;
            pointer->ice = L;
            pointer->box.pos = {x - r, y - r};
            pointer->box.size = {2 * r, 2 * r};
            pointer->read = [m, j] { return m ? m->getParamQuantity(j)->getScaledValue() : .5f; };
            if (m) {
                pointer->font = face->font;
                pointer->legends = [m, j] {
                    return F::legends(bandAt(m->bands.load(std::memory_order_relaxed), j));
                };
            }
            addChild(pointer);
            auto *trace = new PassiveDisplay;
            float scale = r / 74;
            trace->box.pos = {x - 29 * scale, y + 35 * scale};
            trace->box.size = {58 * scale, 24 * scale};
            // Render the live trace exactly once, even while the phase is moving.
            auto &plot = m ? trace->emission : trace->plot;
            plot = [m, j](NVGcontext *vg, Vec size) {
                float w = size.x, h = size.y;
                for (int n = 1; n < 8; ++n)
                    line(vg, n * w / 8, 1, n * w / 8, h - 1, .5f, sc::rgbHex(L ? 0x21435a : 0x51341d));
                for (int n = 1; n < 4; ++n)
                    line(vg, 1, n * h / 4, w - 1, n * h / 4, .5f, sc::rgbHex(L ? 0x21435a : 0x51341d));
                int pos = m ? m->trace[j].head.load(std::memory_order_acquire) : 0;
                nvgBeginPath(vg);
                for (int k = 0; k < 64; ++k) {
                    float v = m ? m->trace[j].data[(pos + k) % 64].load(std::memory_order_relaxed)
                                : float(4 * std::sin(k * tau / 32));
                    float px = 2 + (w - 4) * k / 63, py = h * (.5f - .075f * v);
                    if (k)
                        nvgLineTo(vg, px, py);
                    else
                        nvgMoveTo(vg, px, py);
                }
                nvgStrokeWidth(vg, 2.8f);
                nvgStrokeColor(vg, L ? nvgRGBA(90, 196, 255, 65) : nvgRGBA(255, 145, 28, 65));
                nvgStroke(vg);
                nvgStrokeWidth(vg, 1.05f);
                nvgStrokeColor(vg, sc::rgbHex(L ? 0x98e7ff : 0xffcd74));
                nvgStroke(vg);
            };
            addChild(trace);
            knob(m, j, {x, y}, D ? 36 : 54);
            if constexpr (L && D) {
                knob(m, M::shape+j, {x-39,177}, 30);
                knob(m, M::width+j, {x,177}, 30);
                knob(m, M::phase+j, {x+39,177}, 30);
            } else if constexpr (L) {
                knob(m, M::shape, {271,84}, 42);
                knob(m, M::width, {271,163}, 42);
            } else if constexpr (D) {
                knob(m, M::range + j, {x - 39, 177}, 30);
                knob(m, 8 + j, {x, 177}, 30);
                knob(m, M::shapeA + j, {x + 39, 177}, 30);
            } else {
                knob(m, 1, {271, 84}, 42);
                knob(m, M::range, {271, 163}, 42);
            }
        }
        if constexpr (D) {
            addChild(createLightCentered<LargeLight<YellowLight>>({189, 101}, m, 0));
        }
        if constexpr (L) {
            const int single[] = {M::phase, M::level, M::coupling, M::ratio};
            const int pair[] = {M::level, M::coupling, M::level+1, M::ratio, M::polarity, M::ratio+1};
            for (int i=0; i<(D ? 6 : 4); ++i)
                knob(m,D ? pair[i] : single[i],motionBank<D>(i),38);
        } else {
            for (int j = 0; j < 6; ++j)
                knob(m, 2 + j, bankPosition(j < 3 ? j : j + 1), 38);
            knob(m, M::drive, bankPosition(3), 38);
            addEncoder<SteppedBaseCenterKnob>(*this, bankPosition(7), m, M::stage, 38);
        }
    }
    void knob(M *m, int i, Vec pos, int size) {
        int jack = M::port(i);
        if (jack < 0) {
            if constexpr (L)
                addEncoder<SteppedBaseCenterKnob>(*this, pos, m, i, size);
            else
                addEncoder(*this, pos, m, i, size);
            return;
        }
        bool stepped = false;
        if constexpr (!L)
            stepped = i >= M::range && i < M::range + (D ? 2 : 1);
        auto addPair = stepped
                           ? &addCvKnobPair<InfluenceRingKnob, SteppedBaseCenterKnob>
                           : &addCvKnobPair<>;
        addPair(
            *this, pos, m, i, M::influence(i),
            [m, i, jack, points = std::array<float, 16>{}]() mutable {
                CvKnobVisualState s;
                if (!m)
                    return s;
                auto *q = m->getParamQuantity(i);
                s.baseNorm = q->getScaledValue();
                int src = !L && D && jack == 1 && !m->inputs[1].isConnected() ? 0 : jack;
                int channels = m->inputs[src].getChannels();
                s.cvConnected = channels > 0;
                auto scale = [&](float v) {
                    return math::clamp((v - q->minValue) / (q->maxValue - q->minValue), 0.f, 1.f);
                };
                float span = std::abs(m->depth(i)) * .5f;
                if constexpr (L) {
                    if (i < M::lanes)
                        span *= float(10./rateOctaves);
                } else {
                    if (i == 0 || (D && i == 1))
                        span *= int(m->value(M::range + i, 0))+selectorOffset == fullRange ? float(10. / fullOctaves) : 5.f;
                    if (i >= M::range && i < M::range + (D ? 2 : 1))
                        span *= 10.f / fullRange;
                    if (!D && i == 2)
                        span *= 2.f;
                }
                s.spanLow = std::max(0.f, s.baseNorm - span);
                s.spanHigh = std::min(1.f, s.baseNorm + span);
                for (int c = 0; c < channels; ++c)
                    points[c] =
                        (!L && !D && i == 2)
                            ? math::clamp(s.baseNorm + m->volts(jack, c) * m->depth(i) * .2f, 0.f, 1.f)
                            : scale(m->value(i, c));
                s.liveNorm = points[0];
                if (m->params[M::all].getValue() > .5f) {
                    s.polyVoices = channels;
                    s.polyLiveNorms = points.data();
                }
                return s;
            },
            [m]() -> const sc::AccentSpec & {
                return m ? m->getAccentSpec() : sc::productAccent(sc::ProductId::Audio);
            },
            encoderGeometry(size), nullptr);
    }
    void appendContextMenu(ui::Menu *menu) override {
        PanelBase::appendContextMenu(menu);
        auto *m = static_cast<M *>(module);
        if (!m)
            return;
        CvVoiceDisplay::appendMenu(menu, m, M::all);
        if constexpr (!L) {
            const auto id = m->id;
            menu->addChild(createCheckMenuItem(
                "Soft sync (reverse)", "",
                [id] {
                    auto *a = sc::findModule<M>(id);
                    return a && a->params[M::soft].getValue() > .5f;
                },
                [id] {
                    auto *a = sc::findModule<M>(id);
                    if (!a)
                        return;
                    auto *edit = new history::ParamChange;
                    edit->name = "change sync mode";
                    edit->paramId = M::soft;
                    edit->moduleId = id;
                    edit->oldValue = a->params[M::soft].getValue();
                    edit->newValue = 1 - edit->oldValue;
                    APP->engine->setParamValue(a, M::soft, edit->newValue);
                    APP->history->push(edit);
                }));
        }
    }
};
} // namespace hertz
void registerHertz(rack::Plugin *p) {
    p->addModel(rack::createModel<hertz::Oscillator<false>, hertz::Panel<false>>("LabHertz"));
    p->addModel(rack::createModel<hertz::Oscillator<true>, hertz::Panel<true>>("LabDoubleHertz"));
    p->addModel(rack::createModel<hertz::Motion<false>, hertz::Panel<false,true>>("LabHuygens"));
    p->addModel(rack::createModel<hertz::Motion<true>, hertz::Panel<true,true>>("LabDoubleHuygens"));
}
