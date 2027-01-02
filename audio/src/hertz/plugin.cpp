#include "../shared/plugin.hpp"
#include <sc/ui.hpp>
#include <sc/laboratory.hpp>
#include "voice.hpp"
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
        int band() { return rangeIndex(module->params[range + paramId].getValue(), 0); }
        float getDisplayValue() override { return float(tuneHz(band(), getValue())); }
        void setDisplayValue(float hz) override {
            if (hz > 0)
                setValue(tunePosition(band(), hz));
        }
    };
    static const char *inputName(int i) {
        static const char *names[] = {"V/OCT", "FINE", "FM", "PM", "PWM", "SYNC", "SHAPE", "RANGE", "DRIVE"};
        static const char *pair[] = {"V/OCT A", "V/OCT B", "FINE A",  "FINE B",  "FM A",  "FM B",
                                     "PULL",    "SYNC",    "SHAPE A", "SHAPE B", "RNG A", "RNG B", "DRIVE"};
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
            configParam<Pitch>(i, -24, 24, tunePosition(fullRange, v), name, " Hz");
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
            configSwitch(range + j, 0, fullRange, fullRange, "Range" + suffix,
                         {"LFO", "Low", "Mid", "High", "FULL"});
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
            return rangeIndex(v, cv);
        if (i == 0 || (D && i == 1))
            return v + cv * (int(value(range + i, ch)) == fullRange ? float(48. / fullOctaves) : 12.f);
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
            int bandA = int(value(range, ch)), bandB = D ? int(value(range + 1, ch)) : 2;
            if (ch == 0)
                bands.store(packBands(bandA, bandB) | (uint32_t(c.stage) << 6), std::memory_order_relaxed);
            c.morph[0] = value(shapeA, ch);
            auto hz = [&](int i, int fine) {
                const int band = i ? bandB : bandA;
                const double octaves = volts(i, ch) * depth(i) + value(fine, ch) / 1200.;
                return limitedHz(band, tuneHz(band, params[i].getValue(), octaves), args.sampleRate);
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
            {"55", "78", "110", "156", "220", "311", "440", "622", "880"},
            {"3.44", "4.86", "6.88", "9.72", "13.8", "19.4", "27.5", "38.9", "55"},
            {"55", "78", "110", "156", "220", "311", "440", "622", "880"},
            {"880", "1.24k", "1.76k", "2.49k", "3.52k", "4.98k", "7.04k", "9.96k", "14.1k"},
            {"0.01", "0.061", "0.38", "2.31", "14.1", "86.7", "532", "3.26k", "20k"}};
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
        static const char *const namesRange[] = {"LFO mHz", "LOW", "MID", "HIGH", "FULL"};
        uint32_t bands = source ? source->bands.load(std::memory_order_relaxed) : packBands(fullRange, fullRange);
        for (int j = 0; j < (D ? 2 : 1); ++j) {
            int band = bandAt(bands, j);
            if constexpr (D) {
                float x = 130 + 118 * j;
                dial(vg, x, 101, 52, legends(band));
                label(vg, x - 42, 58, j ? "B" : "A", 9, ink);
                for (int k = -1; k <= 1; ++k)
                    ticks(vg, x + k * 39, 177, 16, k == -1 ? fullRange : 12, sub);
                label(vg, x - 39, 155, "RANGE", 7, ink);
                label(vg, x - 39, 199, namesRange[band], 7, ink);
                label(vg, x, 199, "FINE", 7.5f, ink);
                label(vg, x + 39, 199, "SHAPE", 7.5f, ink);
            } else {
                dial(vg, 156, 127, 74, legends(band));
                ticks(vg, 271, 84, 23, 20, sub);
                ticks(vg, 271, 163, 23, fullRange, sub);
                label(vg, 271, 114, "FINE", 9, ink);
                label(vg, 271, 131, "RANGE", 8, ink);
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
            label(vg, p.x, p.y + 31, i == 7 ? stages[bands >> 6] : (D ? pair[i] : names[i]), 8, ink, .45f);
        }
    }
};
template <bool D> struct Panel : PanelBase {
    using M = Oscillator<D>;
    explicit Panel(M *m) {
        setModule(m);
        initPanel(pluginInstance, "res/Hertz.svg", "res/Hertz-dark.svg", m);
        auto *chrome = new ThemeFramebuffer;
        chrome->box.size = box.size;
        addChild(chrome);
        if (m)
            chrome->revisionSource = &m->bands;
        auto *header = new LaboratoryBrand(
            pluginInstance, D ? "DOUBLE HERTZ" : "HERTZ", D ? "DUAL VCO" : "VCO",
            D ? "LABORATORY    /    COUPLED OSCILLATORS" : "LABORATORY    /    PRECISION OSCILLATOR");
        header->box.size = box.size;
        addChild(header);
        auto inputCard = [chrome](float y, float height) {
            chrome->addChild(new SectionCard({8, y}, {62, height}, SectionCard::Kind::Input));
        };
        if constexpr (D) {
            inputCard(50, 297);
        } else {
            inputCard(50, 112);
            inputCard(169, 112);
            inputCard(288, 59);
        }
        chrome->addChild(new SectionCard({315, 50}, {37, 297}, SectionCard::Kind::Output));
        auto *face = new Face<D>(m);
        face->box.size = box.size;
        chrome->addChild(face);
        for (int j = 0; j < M::ins; ++j)
            addInput(createInputCentered<InputPort>(inputPosition<D>(j), m, j));
        for (int j = 0; j < 6; ++j)
            addOutput(createOutputCentered<OutputPort>({333.5f, 79.f + 48 * j}, m, j));
        for (int j = 0; j < (D ? 2 : 1); ++j) {
            float x = D ? 130 + 118 * j : 156, y = D ? 101 : 127, r = D ? 52 : 74;
            auto *pointer = new Needle;
            pointer->box.pos = {x - r, y - r};
            pointer->box.size = {2 * r, 2 * r};
            pointer->read = [m, j] { return m ? m->getParamQuantity(j)->getScaledValue() : .5f; };
            if (m) {
                pointer->font = face->font;
                pointer->legends = [m, j] {
                    return Face<D>::legends(bandAt(m->bands.load(std::memory_order_relaxed), j));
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
                    line(vg, n * w / 8, 1, n * w / 8, h - 1, .5f, sc::rgbHex(0x51341d));
                for (int n = 1; n < 4; ++n)
                    line(vg, 1, n * h / 4, w - 1, n * h / 4, .5f, sc::rgbHex(0x51341d));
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
                nvgStrokeColor(vg, nvgRGBA(255, 145, 28, 65));
                nvgStroke(vg);
                nvgStrokeWidth(vg, 1.05f);
                nvgStrokeColor(vg, sc::rgbHex(0xffcd74));
                nvgStroke(vg);
            };
            addChild(trace);
            knob(m, j, {x, y}, D ? 36 : 54);
            if constexpr (D) {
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
        for (int j = 0; j < 6; ++j)
            knob(m, 2 + j, bankPosition(j < 3 ? j : j + 1), 38);
        knob(m, M::drive, bankPosition(3), 38);
        addEncoder<SteppedBaseCenterKnob>(*this, bankPosition(7), m, M::stage, 38);
    }
    void knob(M *m, int i, Vec pos, int size) {
        int jack = M::port(i);
        if (jack < 0) {
            addEncoder(*this, pos, m, i, size);
            return;
        }
        auto addPair = i >= M::range && i < M::range + (D ? 2 : 1)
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
                int src = D && jack == 1 && !m->inputs[1].isConnected() ? 0 : jack;
                int channels = m->inputs[src].getChannels();
                s.cvConnected = channels > 0;
                auto scale = [&](float v) {
                    return math::clamp((v - q->minValue) / (q->maxValue - q->minValue), 0.f, 1.f);
                };
                float span = std::abs(m->depth(i)) * .5f;
                if (i == 0 || (D && i == 1))
                    span *= int(m->value(M::range + i, 0)) == fullRange ? float(10. / fullOctaves) : 2.5f;
                if (i >= M::range && i < M::range + (D ? 2 : 1))
                    span *= 10.f / fullRange;
                if (!D && i == 2)
                    span *= 2.f;
                s.spanLow = std::max(0.f, s.baseNorm - span);
                s.spanHigh = std::min(1.f, s.baseNorm + span);
                for (int c = 0; c < channels; ++c)
                    points[c] =
                        (!D && i == 2)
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
};
} // namespace hertz
void registerHertz(rack::Plugin *p) {
    p->addModel(rack::createModel<hertz::Oscillator<false>, hertz::Panel<false>>("Hertz"));
    p->addModel(rack::createModel<hertz::Oscillator<true>, hertz::Panel<true>>("DoubleHertz"));
}
