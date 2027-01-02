#include "../shared/plugin.hpp"
#include <sc/ui.hpp>
#include <sc/passive_display.hpp>
#include <sc/transport.hpp>
#include "engine.hpp"
#include "playback.hpp"
#include "ghosts.hpp"
namespace afterform {
using namespace rack;
enum Control {
    CyclesA,
    CyclesB,
    Blend,
    Drive,
    Memory,
    Return,
    Tension,
    Diffuse,
    Impact,
    Pitch,
    FM,
    Phase,
    Ghost,
    Age,
    Decay,
    Drift,
    Count
};
enum Param {
    Freeze = 2 * Ghost,
    Capture,
    Strike,
    ModeParam,
    DriveParam,
    GhostBase,
    GhostInfluence = GhostBase + 4,
    Params = GhostInfluence + 4
};
// Keep the original twelve base and influence IDs and the five action IDs.
constexpr int baseId(int i) {
    return i < Ghost ? i : GhostBase + i - Ghost;
}
constexpr int depthId(int i) {
    return i < Ghost ? i + Ghost : GhostInfluence + i - Ghost;
}
enum Input { InA, SyncA, InB, SyncB, Take, Hold, Excite, Oct, Reset, CV, Inputs = CV + Count };
enum Output { Main, Sub, Eoc, Env, A, B, Outputs };
struct Spec {
    const char* label;
    const char* name;
    float init;
};
constexpr Spec specs[] = {{"CYC A", "Sync periods A", 1},
                          {"CYC B", "Sync periods B", 1},
                          {"BLEND", "Source blend", .5},
                          {"DRIVE", "Drive", 0},
                          {"MEMORY", "Memory", .6},
                          {"RETURN", "Return to source", .3},
                          {"TENSION", "String tension", .5},
                          {"DIFFUSE", "Diffusion", .2},
                          {"IMPACT", "Excitation depth", .6},
                          {"PITCH", "Pitch", .5},
                          {"FM", "Frequency modulation", .5},
                          {"PHASE", "Phase offset", 0},
                          {"GHOST", "Historical wave mix", 0},
                          {"AGE", "First ghost age", .3},
                          {"DECAY", "Ghost half-life", .5},
                          {"DRIFT", "Ghost phase drift", .35}};
constexpr const char* modes[] = {"CAPTURE", "LIVE", "ACCUMULATE"};
constexpr const char* models[] = {"ORIGINAL", "TAPE", "IRON", "WDF", "WDF + ADAA", "HYBRID"};
struct Afterform : sc::ui::CvBankModule {
    Recorder rec[2];
    String body;
    Ghosts ghosts;
    std::atomic<float> ghostPlot[N]{}, mixPlot[N]{};
    bool wasWet = false;
    Playback::Plans plans;
    Playback playback[3];
    float phaseOffset = 0, phaseSlope = 0;
    bool initialPhase = true;
    void invalidatePlayback() {
        for (auto& reader : playback)
            reader.valid = false;
        ghosts.clear();
        wasWet = false;
        initialPhase = true;
        countdown = 0;
    }
    sc::SchmittGate sync[2], take, hold, reset;
    bool external[2]{}, connected[2]{}, oldCap = false, oldStrike = false;
    float phase[16]{}, sub[16]{}, v[Count]{}, kick = 0, energy = 0, lastInput = 0;
    int countdown = 0, frames = 1, screen = 0;
    dsp::PulseGenerator pulse[16];
    std::atomic<float> plot[3][N]{}, values[Count]{};
    std::atomic<int> state[2]{};
    std::atomic<bool> frozen{false};
    Afterform() {
        setDefaultAccent(sc::ProductId::Audio);
        hasSelectableAccent = true;
        config(Params, Inputs, Outputs, 0);
        for (int i = 0; i < Count; i++) {
            const auto& s = specs[i];
            values[i] = s.init;
            if (i < 2) {
                auto* q = configParam(i, 1, 16, 1, s.name);
                q->snapEnabled = true;
                q->smoothEnabled = false;
            } else if (i == Age)
                configParam(baseId(i), 0, 1, s.init, s.name, " s", 0, Ghosts::ageRange, Ghosts::minAge);
            else if (i == Decay)
                configParam(baseId(i), 0, 1, s.init, s.name, " s", 0, 6);
            else
                configParam(baseId(i), 0, 1, s.init, s.name,
                            i == Pitch || i == FM ? " st"
                            : i == Phase          ? "°"
                                                  : "%",
                            0,
                            i == Pitch   ? 48
                            : i == FM    ? 24
                            : i == Phase ? 360
                                         : 100,
                            i == Pitch ? -24
                            : i == FM  ? -12
                                       : 0);
            configParam(depthId(i), -1, 1, 0, std::string(s.name) + " influence", "%", 0, 100);
            configInput(CV + i, std::string(s.name) + " CV");
        }
        configSwitch(Freeze, 0, 1, 0, "Freeze", {"Off", "On"});
        configButton(Capture, "Capture next complete window");
        configButton(Strike, "Strike the wave");
        configSwitch(ModeParam, 0, 2, Live, "Recording", {"Capture", "Live", "Accumulate"});
        configSwitch(DriveParam, 0, ModelCount - 1, Original, "Drive model",
                     std::vector<std::string>(std::begin(models), std::end(models)))
            ->randomizeEnabled = false;
        const char* ins[] = {"Audio A",
                             "Cycle sync A",
                             "Audio B",
                             "Cycle sync B",
                             "Capture trigger",
                             "Freeze gate",
                             "Excitation audio or trigger",
                             "Playback pitch (1 V/oct)",
                             "Reset playback phase"};
        const char* outs[] = {"Oscillator",          "Sub octave", "End of cycle",
                              "Excitation envelope", "Captured A", "Captured B"};
        for (int i = 0; i < CV; i++)
            configInput(i, ins[i]);
        for (int i = 0; i < Outputs; i++)
            configOutput(i, outs[i]);
        for (auto& row : plot)
            for (auto& x : row)
                x = 0;
        for (auto& x : state)
            x = 0;
    }
    int choice(int i) { return int(std::round(params[i].getValue())); }
    float base(int i) {
        float x = params[baseId(i)].getValue();
        return i < 2 ? (x - 1) / 15 : x;
    }
    sc::ui::CvModResult mod(int i) {
        auto r = sc::ui::evaluateCvModulation(base(i), params[depthId(i)].getValue(),
                                              clean(inputs[CV + i].getVoltage()), -10, 10, false);
        if (i < 2)
            r.liveNorm = std::round(r.liveNorm * 15) / 15;
        return r;
    }
    void onReset(const ResetEvent& e) override {
        CvBankModule::onReset(e);
        for (auto& r : rec) {
            r.restart();
            r.valid = false;
            r.wave.fill(0);
            r.period = 0;
        }
        body = {};
        invalidatePlayback();
        countdown = screen = 0;
        energy = kick = lastInput = 0;
        for (auto& g : sync)
            g.reset();
        take.reset();
        hold.reset();
        reset.reset();
        oldCap = oldStrike = false;
        for (int i = 0; i < 16; i++) {
            phase[i] = sub[i] = 0;
            pulse[i].reset();
        }
    }
    void onSampleRateChange(const SampleRateChangeEvent&) override {
        for (auto& r : rec)
            r.restart();
        countdown = 0;
    }
    json_t* dataToJson() override {
        auto* data = CvBankModule::dataToJson();
        for (int i = 0; i < 3; i++) {
            if (i < 2 && state[i].load() <= 0)
                continue;
            auto* a = json_array();
            for (auto& x : plot[i])
                json_array_append_new(a, json_real(x.load()));
            json_object_set_new(data, i == 0 ? "waveA" : i == 1 ? "waveB" : "shape", a);
        }
        return data;
    }
    void dataFromJson(json_t* data) override {
        CvBankModule::dataFromJson(data);
        for (int i = 0; i < 3; i++) {
            auto* a = json_object_get(data, i == 0 ? "waveA" : i == 1 ? "waveB" : "shape");
            if (json_array_size(a) != N)
                continue;
            auto& dest = i == 2 ? body.shape : rec[i].wave;
            for (int j = 0; j < N; j++)
                plot[i][j] = dest[j] = std::clamp(clean(json_number_value(json_array_get(a, j))), -2.f, 2.f);
            if (i < 2) {
                rec[i].valid = true;
                state[i] = 1;
            }
        }
        body.prior = body.shape;
        invalidatePlayback();
    }
    void process(const ProcessArgs& args) override {
        auto volts = [&](int i) { return clean(inputs[i].getVoltage()); };
        bool cap = params[Capture].getValue() > .5f, hit = params[Strike].getValue() > .5f;
        bool request = take.process(volts(Take)) || (cap && !oldCap);
        hold.process(volts(Hold));
        bool stop = hold.isHigh() || params[Freeze].getValue() > .5f;
        bool rewind = reset.process(volts(Reset));
        float input = volts(Excite) * .2f;
        float delta = input - lastInput;
        lastInput = input;
        if (!stop) {
            if (hit && !oldStrike)
                kick = 1;
            if (std::abs(delta) > std::abs(kick))
                kick = std::clamp(delta, -1.f, 1.f);
        } else
            kick = 0;
        oldCap = cap;
        oldStrike = hit;
        int mode = choice(ModeParam);
        if (countdown <= 0) {
            for (int i = 0; i < Count; i++) {
                v[i] = mod(i).liveNorm;
                if (i < 2)
                    v[i] = 1 + std::round(v[i] * 15);
                values[i] = v[i];
            }
        }
        for (int i = 0; i < 2; i++) {
            int id = i * 2;
            bool ext = inputs[id + 1].isConnected(), active = inputs[id].isConnected();
            if (ext != external[i] || active != connected[i]) {
                rec[i].restart();
                sync[i].reset();
                external[i] = ext;
                connected[i] = active;
            }
            float x = volts(id);
            bool edge = sync[i].process(ext ? volts(id + 1) : x * 10 + .55f);
            if (active)
                rec[i].push(x, edge, int(v[i]), mode, v[Memory], stop, request && !stop);
        }
        if (countdown <= 0) {
            frames = countdown = std::max(1, int(args.sampleRate / 500));
            if (!stop) {
                float mix = rec[0].valid ? (rec[1].valid ? v[Blend] : 0) : 1;
                body.advance(rec[0].wave, rec[1].wave, mix, v[Drive], v[Memory], v[Return], v[Tension],
                             v[Diffuse], kick * v[Impact] * .52f, choice(DriveParam),
                             args.sampleRate / frames);
                energy = std::max(energy * .98f, std::abs(kick) * v[Impact]);
            } else
                body.prior = body.shape;
            ghosts.advance(body.shape, args.sampleRate / frames, stop, v[Ghost], v[Age], v[Decay], v[Drift]);
            if (initialPhase)
                phaseOffset = v[Phase];
            initialPhase = false;
            phaseSlope = (v[Phase] - phaseOffset) / frames;
            for (int i = 0; i < 3; i++) {
                auto& reader = playback[i];
                if (!outputs[i == 2 ? Main : A + i].isConnected()) {
                    reader.valid = false;
                    continue;
                }
                if (i == 2)
                    reader.update(plans, ghosts.output, !stop || wasWet || v[Ghost] > 0);
                else {
                    reader.update(plans, rec[i].wave, rec[i].dirty);
                    rec[i].dirty = false;
                }
            }
            wasWet = v[Ghost] > 0;
            kick = 0;
            if (--screen <= 0) {
                screen = 10;
                frozen = stop;
                for (int i = 0; i < 2; i++)
                    state[i] = rec[i].overflow ? -2
                               : rec[i].armed  ? -1
                               : rec[i].valid  ? std::max(1, rec[i].period)
                                               : 0;
                for (int i = 0; i < N; i++) {
                    plot[0][i] = rec[0].wave[i];
                    plot[1][i] = rec[1].wave[i];
                    plot[2][i] = body.shape[i];
                    ghostPlot[i] = ghosts.wet[i];
                    mixPlot[i] = ghosts.output[i];
                }
            }
        }
        float t = 1.f - float(--countdown) / frames;
        phaseOffset = countdown ? phaseOffset + phaseSlope : v[Phase];
        int voices = std::max(1, inputs[Oct].getChannels());
        for (int i : {Main, Sub, Eoc, A, B})
            outputs[i].setChannels(voices);
        outputs[Env].setVoltage(10 * energy);
        float pitch = 4 * v[Pitch] + 2 * mod(FM).liveNorm - 3;
        for (int c = 0; c < voices; c++) {
            float step = std::min(.45f, dsp::FREQ_C4 * args.sampleTime *
                                            std::exp2(pitch + clean(inputs[Oct].getVoltage(c))));
            if (rewind) {
                phase[c] = sub[c] = 0;
                pulse[c].reset();
            }
            float p = phase[c] + phaseOffset;
            p -= std::floor(p);
            Playback::Band band(step + phaseSlope);
            for (int i = 0; i < 3; i++)
                if (playback[i].valid)
                    outputs[i == 2 ? Main : A + i].setVoltage(5 * playback[i].read(band, p, t), c);
            outputs[Sub].setVoltage(5 * std::sin(sc::kFullRotation * sub[c]), c);
            phase[c] += step;
            sub[c] += step * .5f;
            if (sub[c] >= 1)
                sub[c] -= 1;
            if (phase[c] >= 1) {
                phase[c] -= 1;
                pulse[c].trigger(std::min(.001f, .45f * args.sampleTime / step));
            }
            outputs[Eoc].setVoltage(pulse[c].process(args.sampleTime) ? 10 : 0, c);
        }
    }
};
struct Panel : sc::ui::CvBankPanel {
    Afterform* source;
    static void selectValue(int64_t id, int p, int n) {
        auto* m = sc::findModule<Afterform>(id);
        if (!m || m->choice(p) == n)
            return;
        auto* q = m->getParamQuantity(p);
        auto* h = new history::ParamChange;
        h->moduleId = id;
        h->paramId = p;
        h->name = "set " + q->name;
        h->oldValue = q->getValue();
        h->newValue = n;
        q->setValue(n);
        APP->history->push(h);
    }
    explicit Panel(Afterform* m) : source(m) {
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/Afterform.svg"),
                             asset::plugin(pluginInstance, "res/Afterform-dark.svg")));
        auto* chrome =
            sc::ui::addPanelBrand(*this, pluginInstance, "afterform", 20, 390, true, "SIGNAL CULT AUDIO");
        sc::ui::addPanelScrews(*this, m);
        using Card = sc::ui::SectionCard;
        using Caption = sc::ui::Caption;
        auto row = [](int i) { return sc::ui::rowY(i, sc::ui::PanelGrid::Compact); };
        auto accent = [m]() -> const sc::AccentSpec& {
            return m ? m->getAccentSpec() : sc::productAccent(sc::ProductId::Audio);
        };
        chrome->addChild(new Card({12, 49}, {64, 295}, Card::Kind::Input));
        chrome->addChild(new Card({556, 49}, {62, 295}, Card::Kind::Output));

        auto* display = new sc::ui::PassiveDisplay;
        display->box = {{334, 49}, {216, 242}};
        display->plot = [this](NVGcontext* vg, math::Vec) { render(vg, true); };
        addChild(display);
        constexpr int inputRows[] = {1, 2, 3, 4, 6, 5, 7, 0, 8};
        constexpr const char* inText[] = {"IN A", "SYNC A", "IN B",   "SYNC B", "CAP",
                                          "FRZ",  "EXCITE", "1V/OCT", "RST"};
        constexpr int outRows[] = {8, 7, 0, 1, 4, 5};
        constexpr const char* outText[] = {"OUT", "SUB", "EOC", "ENV", "A", "B"};
        for (int i = 0; i < CV; i++) {
            float x = 27, y = row(inputRows[i]);
            addInput(createInputCentered<sc::ui::InputPort>({x, y}, m, i));
            chrome->addChild(new Caption({x + 13, y - 8}, {36.f, 16}, inText[i], 8.3f));
        }
        for (int i = 0; i < Outputs; i++) {
            addOutput(createOutputCentered<sc::ui::OutputPort>({603, row(outRows[i])}, m, i));
            chrome->addChild(new Caption({556, row(outRows[i]) - 8}, {34, 16}, outText[i], 8.3f, true));
        }

        for (int b = 0; b < 2; b++) {
            float x = 82 + 126 * b;
            auto* card = new Card({x, 49}, {120, 258}, Card::Kind::Cv, 8);
            card->rowStep = 32;
            card->firstDividerY = 33;
            chrome->addChild(card);
            for (int j = 0; j < 8; j++) {
                int i = j < 6 ? b * 6 + j : Ghost + 2 * b + j - 6;
                float y = row(j);
                auto* jack = createInputCentered<sc::ui::InputPort>({x + 16, y}, m, CV + i);
                addInput(jack);
                auto visual = [m, i] {
                    sc::ui::CvKnobVisualState st;
                    st.baseNorm = m ? m->base(i) : i < 2 ? 0 : specs[i].init;
                    if (m) {
                        auto v = m->mod(i);
                        st.cvConnected = m->inputs[CV + i].isConnected();
                        st.liveNorm = v.liveNorm;
                        st.spanLow = v.spanLow;
                        st.spanHigh = v.spanHigh;
                    }
                    return st;
                };
                using namespace sc::ui;
                math::Vec center{x + 104, y};
                auto pair = i < 2 ? addCvKnobPair<InfluenceRingKnob, SteppedBaseCenterKnob>(
                                        *this, center, m, baseId(i), depthId(i), visual, accent)
                                  : addCvKnobPair(*this, center, m, baseId(i), depthId(i), visual, accent);
                registerCvRow(jack, center.x, pair);
                chrome->addChild(new Caption({x + 32, y - 13}, {56, 14}, specs[i].label, 9));
            }
        }
        constexpr int selectors[] = {ModeParam, DriveParam};
        constexpr const char* titles[] = {"RECORDING", "DRIVE MODEL"};
        for (int i = 0; i < 2; i++) {
            int p = selectors[i];
            float x = 82 + 126 * i, y = 321, w = 120;
            chrome->addChild(new Caption({x, y - 14}, {w, 14}, titles[i], 9));
            auto* button = new sc::ui::PanelActionButton;
            button->box = {{x, y}, {w, 24}};
            button->chevron = {pluginInstance, "expand_more"};
            button->accent = [accent] { return sc::panelAccent(accent()); };
            button->value = [m, p]() -> std::string {
                int n = m ? m->choice(p) : p == DriveParam ? 0 : 1;
                if (p == DriveParam)
                    return models[std::clamp(n, 0, int(ModelCount) - 1)];
                return std::string(modes[n]);
            };
            button->hint = button->value;
            if (p == DriveParam)
                button->hint = [m]() -> std::string {
                    constexpr const char* hints[] = {"Original saturation",
                                                     "Rate-dependent tape memory per phase point",
                                                     "Dynamic transformer core",
                                                     "WDF diode clipper",
                                                     "WDF diodes with antiderivative antialiasing",
                                                     "Tape, transformer and WDF diodes with ADAA"};
                    return hints[m ? std::clamp(m->choice(DriveParam), 0, int(ModelCount) - 1) : 0];
                };
            button->activate = [m, p] {
                if (!m)
                    return;
                auto* menu = createMenu();
                menu->addChild(createMenuLabel(m->getParamQuantity(p)->name));
                auto* q = m->getParamQuantity(p);
                for (int n = int(q->getMinValue()); n <= int(q->getMaxValue()); n++) {
                    menu->addChild(createCheckMenuItem(
                        p == DriveParam ? std::string(models[n]) : std::string(modes[n]), "",
                        [id = m->id, p, n] {
                            auto* a = sc::findModule<Afterform>(id);
                            return a && a->choice(p) == n;
                        },
                        [id = m->id, p, n] { selectValue(id, p, n); }));
                }
            };
            addChild(button);
        }
        constexpr const char* labels[] = {"FREEZE", "CAPTURE", "STRIKE"};
        for (int i = 0; i < 3; i++) {
            float x = 370.f + 72 * i;
            auto* pad = createParam<sc::ui::TransportPad>({x - 15.75f, 300}, m, Freeze + i);
            pad->setCompact();
            pad->plugin = pluginInstance;
            pad->momentary = i != 0;
            pad->accent = [accent] { return sc::displayAccent(accent()); };
            if (i == 1)
                pad->record = true;
            else
                pad->offIcon = sc::ui::PanelIcon(pluginInstance, i == 0 ? "pause" : "play_arrow");
            if (i == 0)
                pad->effective = [m] {
                    return m && (m->frozen.load() || m->params[Freeze].getValue() > .5f);
                };
            addParam(pad);
            chrome->addChild(new Caption({x - 24, 329}, {48, 14}, labels[i], 8.f));
        }
    }
    void appendContextMenu(ui::Menu* menu) override {
        CvBankPanel::appendContextMenu(menu);
        sc::addAccentMenu(menu, source);
    }
    void draw(const DrawArgs& args) override {
        CvBankPanel::draw(args);
        render(args.vg, false);
    }
    void render(NVGcontext* vg, bool display) {
        auto colors = display ? sc::surfacePalette(true) : sc::surfacePalette();
        auto mint =
            sc::displayAccent(source ? source->getAccentSpec() : sc::productAccent(sc::ProductId::Audio));
        nvgSave(vg);
        auto val = [&](int i) { return source ? source->values[i].load() : specs[i].init; };
        auto text = [&](float x, float y, std::string s, NVGcolor color, float size = 8.5f) {
            if (!APP || !APP->window || !APP->window->uiFont)
                return;
            nvgFontFaceId(vg, APP->window->uiFont->handle);
            nvgFontSize(vg, size);
            nvgTextLetterSpacing(vg, 0);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, color);
            nvgText(vg, x, y, s.c_str(), nullptr);
        };

        if (!display) {
            for (int i = 0; i < Count; i++) {
                float z = val(i);
                std::string label = i < 2 ? string::f("%.0f", z)
                                    : i == Pitch || i == FM
                                        ? string::f("%+.1f st", (z - .5f) * (i == Pitch ? 48 : 24))
                                    : i == Age   ? string::f("%.2f s", Ghosts::minAge + Ghosts::ageRange * z)
                                    : i == Decay ? string::f("%.2f s", 6 * z)
                                    : i == Phase ? string::f("%.0f°", 360 * z)
                                                 : string::f("%.0f%%", z * 100);
                int bank = i < Ghost ? i / 6 : (i - Ghost) / 2;
                int row = i < Ghost ? i % 6 : 6 + (i - Ghost) % 2;
                text(142 + 126 * bank, 72 + 32 * row, label, colors.mutedInk, 8.5f);
            }
            nvgRestore(vg);
            return;
        }
        auto line = [&](float x, float y, float u, float v, NVGcolor c, float w = 1) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x, y);
            nvgLineTo(vg, u, v);
            nvgStrokeColor(vg, c);
            nvgStrokeWidth(vg, w);
            nvgStroke(vg);
        };

        for (int i = 0; i < 3; i++) {
            float top = i * 60, mid = i == 2 ? 184 : top + 36, h = i == 2 ? 37 : 16;
            int status = source && i < 2 ? source->state[i].load() : 0;
            text(24, top + 13, i == 2 ? "OUT" : i ? "B" : "A", mint, 10);
            std::string info;
            if (i == 2)
                info = source && source->frozen.load() ? "FROZEN"
                                                       : modes[source ? source->choice(ModeParam) : Live];
            else if (!source)
                info = "SYNC";
            else if (status == -2)
                info = "TOO LONG";
            else if (status == -1)
                info = "ARMED";
            else if (!source->inputs[2 * i].isConnected())
                info = status ? "STORED" : "NO INPUT";
            else
                info = std::string(source->inputs[2 * i + 1].isConnected() ? "SYNC" : "AUTO") +
                       (status > 1 ? string::f("   %d smp", status) : "   WAIT");
            text(157, top + 13, info, colors.panelInk, 9);
            if (i)
                line(9, top, 207, top, colors.divider);
            line(10, mid, 206, mid, colors.divider);
            for (int k = 0; k < 5; k++)
                line(10 + 49 * k, mid - h, 10 + 49 * k, mid + h, k % 4 ? colors.divider : colors.mutedInk);
            auto trace = [&](const Wave& w, NVGcolor color, float width) {
                nvgBeginPath(vg);
                for (int j = 0; j <= N; j++) {
                    float x = 10 + 196.f * j / N, y = mid - h * std::clamp(w[j % N], -1.3f, 1.3f);
                    if (j)
                        nvgLineTo(vg, x, y);
                    else
                        nvgMoveTo(vg, x, y);
                }
                nvgStrokeWidth(vg, width);
                nvgStrokeColor(vg, color);
                nvgStroke(vg);
            };
            Wave wave;
            for (int k = 0; k < N; k++) {
                float p = float(k) / N;
                wave[k] = source   ? (i == 2 ? source->mixPlot[k].load() : source->plot[i][k].load())
                          : i == 0 ? 2 * p - 1
                          : i == 1 ? std::sin(p * sc::kFullRotation)
                                   : .62f * std::sin(p * sc::kFullRotation) +
                                         .23f * std::sin(5 * p * sc::kFullRotation);
            }
            if (i == 2) {
                bool audible = source && val(Ghost) > 0;
                for (int k = 0; k < N; k++)
                    ghost[k] = audible ? source->ghostPlot[k].load() : lerp(ghost[k], wave[k], .09f);
                trace(ghost, colors.mutedInk, 1);
                if (audible)
                    text(70, top + 13, "GHOST", colors.mutedInk, 8);
            }
            trace(wave, mint, i == 2 ? 1.7f : 1.2f);
        }
        nvgRestore(vg);
    }
    Wave ghost{};
};
} // namespace afterform
void registerAfterform(rack::Plugin* plugin) {
    plugin->addModel(rack::createModel<afterform::Afterform, afterform::Panel>("Afterform"));
}
