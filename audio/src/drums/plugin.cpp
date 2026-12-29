#include "../shared/plugin.hpp"
#include <sc/ui.hpp>
#include "voice.hpp"

namespace drums {
using namespace rack;
enum Control { ModelSelect, Tune, Decay, Tone, Snap, Level, Count };
enum Jack { Trigger = Count, Velocity, Open };
constexpr const char* labels[] = {"MODEL", "TUNE", "DECAY", "TONE", "SNAP", "LEVEL"};

template <Instrument I> struct Drum : sc::ui::CvBankModule {
    Voice<I> voice;
    sc::SchmittGate hit, open;
    Drum() {
        config(Count * 2, I == Hats ? Open + 1 : Velocity + 1, 1, 3);
        setDefaultAccent(sc::ProductId::Audio);
        hasSelectableAccent = true;
        configSwitch(ModelSelect, 0, 2, 1, "Machine", {"606", "808", "909"});
        for (int i = 0; i < Count; ++i) {
            if (i)
                configParam(i, 0, 1, i == Level ? .8f : .5f, labels[i], "%", 0, 100);
            configParam(i + Count, -1, 1, 0, std::string(labels[i]) + " influence", "%", 0, 100);
            configInput(i, std::string(labels[i]) + " CV");
        }
        configInput(Trigger, I == Hats ? "Closed hat trigger" : "Trigger");
        configInput(Velocity, "Velocity (0 to 10 V)");
        if constexpr (I == Hats)
            configInput(Open, "Open hat trigger");
        configOutput(0, "Audio");
    }
    float base(int i) { return params[i].getValue() / (i == ModelSelect ? 2.f : 1.f); }
    float volts(int i, float normal = 0) {
        float v = inputs[i].getNormalVoltage(normal);
        return std::isfinite(v) ? v : 0;
    }
    sc::ui::CvModResult mod(int i) {
        return sc::ui::evaluateCvModulation(base(i), params[i + Count].getValue(), volts(i), -10, 10, false);
    }
    void onReset(const ResetEvent& e) override {
        Module::onReset(e);
        hit.reset();
        open.reset();
        voice = {};
    }
    void process(const ProcessArgs& args) override {
        bool closed = hit.process(volts(Trigger));
        bool opened = I == Hats && open.process(volts(Open));
        if (closed || opened) {
            auto machine = Machine(int(2 * mod(ModelSelect).liveNorm + .5f));
            voice.strike(args.sampleRate, machine, mod(Tune).liveNorm, mod(Decay).liveNorm,
                         mod(Tone).liveNorm, mod(Snap).liveNorm, mod(Level).liveNorm,
                         std::clamp(volts(Velocity, 10) * .1f, 0.f, 1.f), opened && !closed);
        }
        if (closed || opened || (args.frame & 255) == 0)
            for (int i = 0; i < 3; ++i)
                lights[i].setBrightness(voice.model == i ? 1.f : 0.f);
        outputs[0].setVoltage(5 * voice.next());
    }
};

template <Instrument I> struct Panel : sc::ui::CvBankPanel {
    Panel(Drum<I>* m) {
        using namespace sc::ui;
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/Drums.svg"),
                             asset::plugin(pluginInstance, "res/Drums-dark.svg")));
        addPanelScrews(*this, m);
        auto* chrome = addPanelBrand(*this, pluginInstance,
                                     I == Kick    ? "KICK"
                                     : I == Snare ? "SNARE"
                                                  : "HATS",
                                     20, 0, true, "SIGNAL CULT AUDIO");
        using K = SectionCard::Kind;
        auto label = [&](float x, float y, const char* s, bool inverted = false) {
            chrome->addChild(new Caption({x - 24, y - 6}, {48, 12}, s, 9, inverted));
        };
        chrome->addChild(new SectionCard({12, 48}, {156, 45}, K::Input));
        const int ports = I == Hats ? 3 : 2;
        for (int i = 0; i < ports; ++i) {
            float x = 12 + (i + .5f) * 156 / ports;
            addInput(createInputCentered<InputPort>({x, 64}, m, Trigger + i));
            label(x, 84, i == 1 ? "VEL" : i == 2 ? "OPEN" : I == Hats ? "CLOSE" : "TRIG");
        }
        chrome->addChild(new SectionCard({12, 96}, {156, 210}, K::Cv, Count));
        for (int i = 0; i < Count; ++i) {
            float y = 113.5f + 35 * i;
            auto* port = createInputCentered<InputPort>({31, y}, m, i);
            addInput(port);
            auto pair = addCvKnobPair(
                *this, {149, y}, m, i, Count + i,
                [m, i] {
                    CvKnobVisualState s;
                    s.baseNorm = i == Level ? .8f : .5f;
                    if (m) {
                        auto v = m->mod(i);
                        s.baseNorm = m->base(i);
                        s.spanLow = v.spanLow;
                        s.spanHigh = v.spanHigh;
                        s.liveNorm = v.liveNorm;
                        s.cvConnected = m->inputs[i].isConnected();
                    }
                    return s;
                },
                [m]() -> const sc::AccentSpec& {
                    return m ? m->getAccentSpec() : sc::productAccent(sc::ProductId::Audio);
                });
            registerCvRow(port, 149, pair);
            label(90, y, labels[i]);
        }
        for (int i = 0; i < 3; ++i) {
            float x = 26 + 31 * i;
            addChild(createLightCentered<SmallLight<GreenLight>>({x, 320}, m, i));
            label(x, 335, i == Six ? "606" : i == Eight ? "808" : "909");
        }
        chrome->addChild(new SectionCard({106, 310}, {62, 36}, K::Output));
        label(122, 328, "OUT", true);
        addOutput(createOutputCentered<OutputPort>({150, 328}, m, 0));
    }
    void appendContextMenu(ui::Menu* menu) override {
        sc::ui::CvBankPanel::appendContextMenu(menu);
        sc::addAccentMenu(menu, static_cast<Drum<I>*>(module));
    }
};
} // namespace drums

void registerDrums(rack::Plugin* plugin) {
    using namespace drums;
    plugin->addModel(rack::createModel<Drum<Kick>, Panel<Kick>>("Kick"));
    plugin->addModel(rack::createModel<Drum<Snare>, Panel<Snare>>("Snare"));
    plugin->addModel(rack::createModel<Drum<Hats>, Panel<Hats>>("Hats"));
}
