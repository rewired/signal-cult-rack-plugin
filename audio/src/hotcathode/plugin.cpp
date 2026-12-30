#include "../shared/plugin.hpp"
#include "../tubes/calibrated.hpp"
#include "../tubes/ecc83_coupled.hpp"
#include <type_traits>
#include <sc/ui.hpp>
#include <sc/passive_display.hpp>
#include "glass.hpp"

namespace hot {
using namespace rack;
enum Control { Drive, Bias, Load, Supply, Level, Mix, Count };
static constexpr const char* labels[] = {"Drive", "Bias", "Load", "Supply", "Level", "Mix"};
static constexpr float defaults[] = {1.f / 6, float(tubes::Fitted6P1::trim / 3.3), 1, .28f, .5f, 1};
static constexpr float range[] = {6, 3.3f, 230, 25, 2, 100};
static constexpr float offset[] = {0, 0, 100, 5, 0, 0};
static constexpr const char* units[] = {"x", " V", " kOhm", " V", "x", "%"};

constexpr int gridModel = 2 * Count + 2, specimenSeed = gridModel + 1;
constexpr int tubeType = 2 * Count + 1;
static constexpr float valveRange[] = {6, 4, 78, 150, 2, 100};
static constexpr float valveOffset[] = {0, -4, 22, 150, 0, 0};
inline float physical(int i, float value, bool ecc) {
    return ecc ? valveOffset[i] + valveRange[i] * value : offset[i] + range[i] * value;
}
struct TubeQuantity : engine::ParamQuantity {
    bool ecc() { return module && module->params[tubeType].getValue() >= .5f; }
    float getDisplayValue() override {
        return physical(paramId, getValue(), ecc());
    }
    void setDisplayValue(float value) override {
        if (ecc())
            setValue((value - valveOffset[paramId]) / valveRange[paramId]);
        else
            ParamQuantity::setDisplayValue(value);
    }
};

struct Channel {
    tubes::ECC83Circuit valve;
    tubes::CoupledCircuit coupled;
    tubes::BasicCircuit reference;
    tubes::CalibratedCircuit fitted;
    dsp::Upsampler<2, 16> up;
    dsp::Decimator<2, 16> down;
    // 32-tap linear phase FIRs, read on the second oversample.
    float delay[15]{};
    int head = 0;
    float dc = 0, light = 0;
    void reset() {
        valve = {};
        coupled = {};
        reference = {};
        fitted = {};
        up.reset();
        down.reset();
        std::fill_n(delay, 15, 0.f);
        head = 0;
        dc = light = 0;
    }
    template <class Stage>
    float tick(Stage& circuit, float x, const float* v, float rate, tubes::OperatingPoint& pt) {
        float dry = delay[head];
        delay[head] = x;
        head = (head + 1) % 15;
        constexpr bool ecc = std::is_same_v<Stage, tubes::ECC83Circuit> ||
                             std::is_same_v<Stage, tubes::CoupledCircuit>;
        typename Stage::Settings s;
        if constexpr (ecc)
            s = {physical(Supply, v[Supply], true), physical(Bias, v[Bias], true),
                 1000. * physical(Load, v[Load], true)};
        else
            s = {5. + 25. * v[Supply], 3.3 * v[Bias], 100e3 + 230e3 * v[Load]};
        float block[2];
        up.process(x, block);
        for (float& z : block) {
            auto next = circuit.process(s, .6 * v[Drive] * z, 2. * rate);
            pt = next.tube;
            // Undo the common-cathode inversion before parallel mixing.
            z = (ecc ? -1.f / 6 : -2.f) * float(next.audio);
        }
        float wet = down.process(block);
        dc += (wet - dc) * (31.416f / rate);
        float signal = dry + v[Mix] * (v[Level] * (wet - dc) - dry);
        light += (float(pt.current.plate * 1e6) - light) * (55.f / rate);
        return std::clamp(signal, -12.f, 12.f);
    }
};

struct HotCathode : sc::ui::CvBankModule {
    enum { Left = Count, Right };
    enum { PlateA, PlateB, GridA, GridB, GlowA, GlowB, OutR, OutL, Outputs };
    enum { ModelSelect = 2 * Count };
    int seed = -1;
    bool original = false, valve = false;
    float transition = 1, previous[2]{}, anchor[2]{};
    bool ecc() { return params[tubeType].getValue() >= .5f; }
    Channel channels[2];
    float smoothed[Count]{};
    std::atomic<float> live[Count], microamps[2];
    int frame = 0;
    bool started = false;
    HotCathode() {
        config(specimenSeed + 1, Count + 2, Outputs, 0);
        configSwitch(gridModel, 0, 1, 1, "ECC83 circuit", {"A - Original", "B - Coupled"});
        configSwitch(specimenSeed, 0, 8, 0, "Specimen seed",
                     {"0 - Matched", "1", "2", "3", "4", "5", "6", "7", "8"});
        configSwitch(tubeType, 0, 1, 0, "Tube type", {"6P1", "ECC83 / 12AX7"});
        configSwitch(ModelSelect, 0, 1, 1, "Circuit", {"A - Original", "B - Calibrated"});
        setDefaultAccent(sc::ProductId::Audio);
        for (int i = 0; i < Count; i++) {
            live[i] = defaults[i];
            configParam<TubeQuantity>(i, 0, 1, defaults[i], labels[i], units[i], 0, range[i], offset[i]);
            configParam(i + Count, -1, 1, 0, std::string(labels[i]) + " influence", "%", 0, 100);
            configInput(i, std::string(labels[i]) + " CV");
        }
        configInput(Left, "Left / mono");
        configInput(Right, "Right (normalled from left)");
        for (int i = 0; i < 2; ++i) {
            microamps[i] = 18.f;
            std::string side = i ? "B" : "A";
            configOutput(PlateA + i, side + " plate voltage (6P1 /3, ECC83 /30)");
            configOutput(GridA + i, side + " grid current (1 V per 10 uA 6P1, 50 uA ECC83)");
            configOutput(GlowA + i, side + " glow envelope");
        }
        configOutput(OutL, "Left / mono");
        configOutput(OutR, "Right");
        configBypass(Left, OutL);
        configBypass(Right, OutR);
    }
    sc::ui::CvModResult mod(int i) {
        float v = inputs[i].getVoltage();
        return sc::ui::evaluateCvModulation(params[i].getValue(), params[i + Count].getValue(),
                                            std::isfinite(v) ? v : 0.f, -10, 10, false);
    }
    void clear() {
        for (auto& c : channels)
            c.reset();
        transition = 1;
        started = false;
        frame = 0;
    }
    void onSampleRateChange(const SampleRateChangeEvent&) override { clear(); }
    void onBypass(const BypassEvent&) override { clear(); }
    void onReset(const ResetEvent& e) override {
        CvBankModule::onReset(e);
        clear();
    }
    void process(const ProcessArgs& args) override {
        bool selectValve = ecc();
        bool selectA = !selectValve && params[ModelSelect].getValue() < .5f;
        float value = params[specimenSeed].getValue();
        int selected = selectValve && params[gridModel].getValue() >= .5f
            ? (std::isfinite(value) ? int(std::clamp(value, 0.f, 8.f) + .5f) : 0) : -1;
        if (selected != seed || selectA != original || selectValve != valve) {
            bool ramp = started;
            clear();
            if (ramp) {
                transition = 0;
                std::copy_n(previous, 2, anchor);
            }
            seed = selected;
            valve = selectValve;
            original = selectA;
        }
        for (int i = 0; i < Count; ++i) {
            float target = mod(i).liveNorm;
            if (!std::isfinite(target))
                target = defaults[i];
            smoothed[i] = started
                              ? smoothed[i] + (target - smoothed[i]) * std::min(1.f, 2000.f * args.sampleTime)
                              : target;
            if (!frame)
                live[i].store(smoothed[i], std::memory_order_relaxed);
        }
        if (!started && seed >= 0)
            for (int i = 0; i < 2; ++i)
                channels[i].coupled.stage = tubes::TriodeStage<tubes::CoupledECC83>(
                    tubes::CoupledECC83::section(seed, i));
        started = true;
        transition = std::min(1.f, transition + 200.f * args.sampleTime);
        float left = inputs[Left].getVoltage();
        for (int i = 0; i < 2; ++i) {
            float x = i ? inputs[Right].getNormalVoltage(left) : left;
            tubes::OperatingPoint pt{};
            auto& ch = channels[i];
            x = std::isfinite(x) ? std::clamp(x, -12.f, 12.f) : 0.f;
            float y = seed >= 0 ? ch.tick(ch.coupled, x, smoothed, args.sampleRate, pt)
                          : valve ? ch.tick(ch.valve, x, smoothed, args.sampleRate, pt)
                          : original ? ch.tick(ch.reference, x, smoothed, args.sampleRate, pt)
                               : ch.tick(ch.fitted, x, smoothed, args.sampleRate, pt);
            if (transition < 1)
                y = anchor[i] + transition * (y - anchor[i]);
            previous[i] = y;
            outputs[i ? OutR : OutL].setVoltage(y);
            outputs[PlateA + i].setVoltage(std::clamp(float(pt.plate / (valve ? 30. : 3.)), 0.f, 10.f));
            outputs[GridA + i].setVoltage(std::clamp(float(pt.current.grid * (valve ? 2e4 : 1e5)), 0.f, 10.f));
            outputs[GlowA + i].setVoltage(std::clamp(ch.light * (valve ? .005f : .25f), 0.f, 10.f));
            if (!frame)
                microamps[i].store(ch.light, std::memory_order_relaxed);
        }
        frame = (frame + 1) & 31;
    }
};
struct Panel : sc::ui::CvBankPanel {
    void appendContextMenu(ui::Menu* menu) override {
        CvBankPanel::appendContextMenu(menu);
        if (!module)
            return;
        menu->addChild(new ui::MenuSeparator);
        const auto id = module->id;
        auto submenu = [&](int param) {
            auto* q = static_cast<engine::SwitchQuantity*>(module->getParamQuantity(param));
            menu->addChild(createIndexSubmenuItem(
                q->name, q->labels,
                [id, param] {
                    auto* m = sc::findModule<HotCathode>(id);
                    return m ? size_t(m->params[param].getValue()) : size_t(0);
                },
                [id, param](size_t option) {
                    auto* m = sc::findModule<HotCathode>(id);
                    if (!m || m->params[param].getValue() == float(option))
                        return;
                    auto* change = new history::ParamChange;
                    change->name = "change " + m->getParamQuantity(param)->name;
                    change->moduleId = id;
                    change->paramId = param;
                    change->oldValue = m->params[param].getValue();
                    change->newValue = float(option);
                    m->getParamQuantity(param)->setValue(float(option));
                    APP->history->push(change);
                }));
        };
        submenu(tubeType);
        if (!static_cast<HotCathode*>(module)->ecc())
            submenu(HotCathode::ModelSelect);
        else {
            submenu(gridModel);
            if (module->params[gridModel].getValue() >= .5f)
                submenu(specimenSeed);
        }
    }
    explicit Panel(HotCathode* m) {
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/HotCathode.svg"),
                             asset::plugin(pluginInstance, "res/HotCathode-dark.svg")));
        auto* chrome =
            sc::ui::addPanelBrand(*this, pluginInstance, "hot cathode", 13, 0, true, "SIGNAL CULT AUDIO");
        sc::ui::addPanelScrews(*this, m);
        using Card = sc::ui::SectionCard;
        chrome->addChild(new Card({12, 47}, {108, 228}, Card::Kind::Cv, 6));
        for (int i = 0; i < Count; i++) {
            float y = sc::ui::rowY(i);
            auto* jack = createInputCentered<sc::ui::InputPort>({31, y}, m, i);
            addInput(jack);
            auto pair = sc::ui::addCvKnobPair(
                *this, {101, y}, m, i, i + Count,
                [m, i] {
                    sc::ui::CvKnobVisualState state;
                    state.baseNorm = m ? m->params[i].getValue() : defaults[i];
                    if (m) {
                        auto v = m->mod(i);
                        state.cvConnected = m->inputs[i].isConnected();
                        state.spanLow = v.spanLow;
                        state.spanHigh = v.spanHigh;
                        state.liveNorm = m->live[i].load(std::memory_order_relaxed);
                    }
                    return state;
                },
                [m]() -> const sc::AccentSpec& {
                    return m ? m->getAccentSpec() : sc::productAccent(sc::ProductId::Audio);
                });
            registerCvRow(jack, 101, pair);
            chrome->addChild(new sc::ui::Caption({45, y - 8}, {42, 16}, string::uppercase(labels[i]), 8.3f));
        }
        chrome->addChild(new Card({12, 279}, {108, 69}, Card::Kind::Input, 2));
        for (int i = 0; i < 2; ++i) {
            float y = sc::ui::rowY(6 + i);
            addInput(createInputCentered<sc::ui::InputPort>({31, y}, m, HotCathode::Left + i));
            chrome->addChild(new sc::ui::Caption({45, y - 8}, {71, 16}, i ? "IN R" : "IN L / MONO", 8.7f));
        }
        chrome->addChild(new Card({378, 47}, {60, 301}, Card::Kind::Output));
        const char* names[] = {"PLATE A", "PLATE B", "GRID A", "GRID B",
                               "GLOW A",  "GLOW B",  "OUT R",  "OUT L/MONO"};
        for (int i = 0; i < HotCathode::Outputs; ++i) {
            // Preserve the saved jack IDs while displaying left above right.
            int row = i == HotCathode::OutL ? 6 : i == HotCathode::OutR ? 7 : i;
            float y = sc::ui::rowY(row) + 3.f * (7 - row) / 7;
            chrome->addChild(new sc::ui::Caption({378, y - 20}, {60, 10}, names[i], 8.f, true));
            addOutput(createOutputCentered<sc::ui::OutputPort>({408, y}, m, i));
        }
        auto* screen = new sc::ui::PassiveDisplay;
        screen->box = {{126, 47}, {246, 301}};
        screen->plot = [m](NVGcontext* vg, Vec) { Glass{vg}.body(m && m->ecc()); };
        screen->emission = [m](NVGcontext* vg, Vec) {
            auto live = [m](int i) { return m ? m->live[i].load(std::memory_order_relaxed) : defaults[i]; };
            bool ecc = m && m->ecc();
            Glass{vg}.light(m ? m->microamps[0].load() : 20.f, m ? m->microamps[1].load() : 20.f,
                            physical(Supply, live(Supply), ecc), physical(Bias, live(Bias), ecc),
                            physical(Load, live(Load), ecc), ecc);
        };
        addChild(screen);
    }
};
} // namespace hot

void registerHotCathode(rack::Plugin* plugin) {
    plugin->addModel(rack::createModel<hot::HotCathode, hot::Panel>("HotCathode"));
}
