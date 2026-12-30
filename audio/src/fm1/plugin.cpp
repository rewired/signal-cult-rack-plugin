#include "../shared/plugin.hpp"
#include "host.hpp"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <osdialog.h>
#include <sc/device_controls.hpp>
#include <sc/passive_display.hpp>
#include <sc/ui.hpp>
#include <thread>

namespace fm1 {
using namespace rack;
using namespace std::chrono_literals;
struct Slot {
    std::array<uint8_t, 24> name;
    uint32_t version, size, flags;
    std::string label() const { return std::string(name.begin(), std::find(name.begin(), name.end(), 0)); }
};
extern "C" {
int scfm_slots(const uint8_t *, Slot *);
int scfm_change(uint8_t *, const uint8_t *, const uint8_t *, size_t);
void *scfm_boot(const uint8_t *, size_t);
void scfm_free(void *);
bool scfm_event(void *, uint8_t, uint8_t, int8_t);
int scfm_install(uint8_t *, const uint8_t *, size_t);
bool scfm_restore(void *, const uint8_t *);
bool scfm_flash(void *, uint8_t *);
bool scfm_select(void *, const uint8_t *);
int scfm_step(void *, const int16_t **, const uint16_t **);
}
struct Event {
    uint8_t kind, id;
    int8_t value;
    uint8_t source = 1; // MIDI. Panel and computer keys use separate bits.
};
struct Frame {
    float l, r;
};
using Pixels = std::array<uint16_t, 240 * 240>;

struct Device : sc::ModuleBase {
    enum { Pitch, Gate, Vel };
    dsp::RingBuffer<Frame, 8192> stream;
    dsp::RingBuffer<Event, 512> notes, controls;
    std::mutex lock;
    Pixels pixels{};
    std::string status = "Load .fm1 or .fwsc";
    std::atomic<bool> resetQueue{false}, stop{false}, active{false};
    std::thread worker;
    sc::SchmittGate gates[16];
    int held[16]{};
    static constexpr size_t preRoll = 2304;
    bool primed = false;
    double phase = 0;
    Frame a{}, b{};
    Device() {
        for (auto &x : mapping)
            x = 0;
        for (auto &x : motion)
            x = 0;
        config(0, 3, 2, 0);
        configInput(Pitch, "Pitch (V/oct)");
        configInput(Gate, "Gate");
        configInput(Vel, "Velocity (0-10 V)");
        configOutput(0, "Left");
        configOutput(1, "Right");
        setDefaultAccent(sc::ProductId::Audio);
    }
    void shutdown() {
        stop = true;
        if (worker.joinable())
            worker.join();
        active = false;
    }
    ~Device() override { shutdown(); }
    void message(std::string s) {
        std::lock_guard<std::mutex> g(lock);
        status = std::move(s);
        pixels.fill(0);
    }
#include "state.inc"
    void run(void *m, OpenHost &host, std::array<uint8_t, 24> select) {
        RenderTimer timer;
        // Allow for bursty WASAPI callbacks, especially when the OS lacks
        // high-resolution timers. Keep a full reserve before playback.
        const size_t reserve = timer.timer ? preRoll : preRoll + 512;
        uint64_t frames = 0;
        // Retain the requested slot across fast saves and boards that have not
        // committed settings. Once Dock stores a selection, defer to its own picker.
        const bool dockPending = select[0] != 0;
        std::array<uint8_t, 4> oldSlot{};
        if (dockPending)
            std::copy_n(state.flash.begin() + 0x9500c, 4, oldSlot.begin());
        std::array<uint64_t, 41> release{}, down{};
        std::array<uint8_t, 41> heldBy{};
        auto save = [&] {
            std::lock_guard<std::mutex> g(stateLock);
            if (m) {
                Bytes flash(flashSize);
                if (!scfm_flash(m, flash.data()))
                    return;
                if (dockPending && !select[0] && std::memcmp(&flash[0x95000], "HRBS", 4) == 0 &&
                    !std::equal(oldSlot.begin(), oldSlot.end(), flash.begin() + 0x9500c))
                    state.select.fill(0);
                state.flash.swap(flash);
            } else {
                state.flash.assign(host.flash(), host.flash() + host.size());
                if (host.projectOut() == 0)
                    state.package.assign(host.file(), host.file() + 4264);
            }
            snapshot = false;
        };
        auto event = [&](Event e) {
            if (m)
                return scfm_event(m, e.kind, e.id, e.value);
            if (e.kind == 1)
                host.control(e.id < 14 ? 0 : 1, e.id < 14 ? e.id : e.id - 14, e.value);
            else if (e.kind == 2)
                host.control(2, e.id, e.value);
            else {
                auto p = host.file();
                p[0] = e.kind;
                p[1] = e.id;
                p[2] = e.value;
                host.midi(e.kind >= 0xf8 ? 1 : (e.kind & 0xe0) == 0xc0 ? 2 : 3);
            }
            return true;
        };
        auto nextSave = std::chrono::steady_clock::now();
        auto refresh = std::chrono::steady_clock::now();
        auto fail = [this] {
            active = false;
            message("Firmware halted");
        };
        int silent = 0;
        while (!stop) {
            if (snapshot || std::chrono::steady_clock::now() >= nextSave) {
                save();
                nextSave = std::chrono::steady_clock::now() + 500ms;
            }
            if (stream.size() >= reserve) {
                timer.wait();
                continue;
            }
            if (m && select[0] && frames >= 66150) {
                if (!scfm_select(m, select.data()))
                    return fail();
                select.fill(0);
            }
            for (uint8_t i = 0; i < 41; i++)
                if (release[i] && frames >= release[i]) {
                    if (!event({1, i, 0}))
                        return fail();
                    release[i] = 0;
                }
            for (auto *q : {&notes, &controls}) {
                while (!q->empty()) {
                    auto e = q->shift();
                    if (e.kind == 1) {
                        if (e.value) {
                            const bool alreadyHeld = heldBy[e.id] != 0;
                            heldBy[e.id] |= e.source;
                            if (alreadyHeld)
                                continue;
                            // Dock scans the keyboard every ~1.1 ms. Short taps
                            // need to survive a scan, not an 80 ms button hold.
                            down[e.id] = frames + (m && e.id >= 14 ? 882 : 3528);
                            release[e.id] = 0;
                        } else {
                            heldBy[e.id] &= ~e.source;
                            if (heldBy[e.id])
                                continue;
                            if (frames < down[e.id]) {
                                release[e.id] = down[e.id];
                                continue;
                            }
                        }
                    }
                    if (!event(e))
                        return fail();
                }
            }
            const int16_t *data = nullptr;
            const uint16_t *lcd = nullptr;
            const float *native = nullptr;
            int n = 128;
            if (m)
                n = scfm_step(m, &data, &lcd);
            else {
                native = host.render();
                lcd = host.pixels();
            }
            if (n > 0)
                frames += n;
            if (n < 0)
                return fail();
            if (n == 0 && ++silent > 150000)
                return fail();
            if (n > 0)
                silent = 0;
            for (int i = 0; i < n; ++i) {
                while (stream.full()) {
                    if (stop)
                        return;
                    timer.wait();
                }
                if (m)
                    stream.push({data[2 * i] * (5.f / 32768), data[2 * i + 1] * (5.f / 32768)});
                else
                    stream.push({native[2 * i] * 5.f, native[2 * i + 1] * 5.f});
                if (!active && stream.size() >= reserve)
                    active = true;
            }
            auto now = std::chrono::steady_clock::now();
            if (now >= refresh) {
                std::lock_guard<std::mutex> g(lock);
                std::copy_n(lcd, pixels.size(), pixels.begin());
                status.clear();
                refresh = now + 33ms;
            }
        }
    }
    void process(const ProcessArgs &args) override {
        Frame out{};
        if ((args.frame & 15) == 0) {
            reconcile();
            for (int i = 0; i < 32 && !notes.full() && midiIn.tryPop(&inputMessage, args.frame); i++) {
                auto &b = inputMessage.bytes;
                if (b.empty() || b[0] < 128)
                    continue;
                if (b.size() == 3 && route(b[0], b[1], b[2]))
                    continue;
                if (!active)
                    continue;
                if (b[0] >= 0xf8) {
                    notes.push({b[0], 0, 0});
                    continue;
                }
                if (b[0] >= 0xf0 || b.size() < ((b[0] & 0xe0) == 0xc0 ? 2u : 3u))
                    continue;
                notes.push({b[0], b[1], int8_t(b.size() > 2 ? b[2] : 0)});
            }
        }
        if (!active) {
            // Preserve pre-roll while the worker is filling the audio queue.
            if (resetQueue) {
                stream.clear();
                resetQueue = false;
            }
            primed = false;
            for (int &h : held)
                h = 0;
        } else {
            for (int i = 0; i < 16; ++i) {
                gates[i].process(inputs[Gate].getVoltage(i));
                bool high = i < inputs[Gate].getChannels() && gates[i].isHigh();
                if (high && !held[i] && !notes.full()) {
                    auto key =
                        uint8_t(std::round(clamp(60.f + 12.f * inputs[Pitch].getPolyVoltage(i), 0.f, 127.f)));
                    auto vel = int8_t(
                        std::round(clamp(inputs[Vel].getNormalPolyVoltage(8.f, i) * 12.7f, 1.f, 127.f)));
                    notes.push({0x90, key, vel});
                    held[i] = key + 1;
                } else if (!high && held[i] && !notes.full()) {
                    notes.push({0x80, uint8_t(held[i] - 1), 0});
                    held[i] = 0;
                }
            }
            if (!primed && stream.size() >= preRoll) {
                a = stream.shift();
                b = stream.shift();
                phase = 0;
                primed = true;
            }
            if (primed) {
                out = {float(a.l + (b.l - a.l) * phase), float(a.r + (b.r - a.r) * phase)};
                phase += 44100.0 / args.sampleRate;
                while (phase >= 1) {
                    if (stream.empty()) {
                        primed = false;
                        break;
                    }
                    a = b;
                    b = stream.shift();
                    phase -= 1;
                }
            }
        }
        outputs[0].setVoltage(out.l);
        outputs[1].setVoltage(out.r);
    }
};

struct Panel : sc::ui::PanelBase {
#include "manager.inc"
#include "mapping_ui.inc"
    sc::ui::PanelButton *keyToggle = nullptr;
    void step() override {
        auto *m = dynamic_cast<Device *>(module);
        if (keyToggle)
            keyToggle->text = m && m->shortcuts ? "KEYS ON" : "KEYS OFF";
        if (m && learnButton) {
            learnButton->text = m->learning == -1 ? "LEARN" : "CANCEL";
            for (int i = 0; i < 7; i++) {
                int delta = m->motion[i].exchange(0);
                if (delta) {
                    auto *dial = static_cast<sc::ui::RelativeEncoder *>(targetWidgets[41 + i]);
                    dial->phase = std::fmod(dial->phase + delta * sc::kFullRotation / 24, sc::kFullRotation);
                }
            }
            unsigned requests = m->hostRequests.exchange(0);
            for (int i = 0; i < 5; i++)
                if (requests & (1u << i)) {
                    auto *action = static_cast<sc::ui::PanelButton *>(targetWidgets[48 + i]);
                    action->activate();
                    break;
                }
        }
        PanelBase::step();
    }
    int image = -1;
    Pixels frame{};
    std::array<unsigned char, 240 * 240 * 4> rgba{};
    bool pressed[24]{};
    static constexpr const char *keys = "ZXCVBNMASDFGHJQWERTYUIOP";
    Panel(Device *m) {
        using namespace sc::ui;
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/FM1.svg"),
                             asset::plugin(pluginInstance, "res/FM1-dark.svg")));
        addPanelScrews(*this, m);
        auto *chrome = addPanelBrand(*this, pluginInstance, "pocketport", 20, 0, true, "SIGNAL CULT AUDIO");
        using K = SectionCard::Kind;
        auto label = [&](float x, float y, float width, std::string text, bool inverse = false) {
            chrome->addChild(new Caption({x - width / 2, y - 6}, {width, 12}, text, 9, inverse));
        };
        chrome->addChild(new SectionCard({12, 50}, {78, 246}, K::Input));
        chrome->addChild(new SectionCard({690, 50}, {78, 246}, K::Output));
        const char *ins[] = {"V/OCT", "GATE", "VEL"};
        for (int i = 0; i < 3; i++) {
            float y = 97 + 76 * i;
            addInput(createInputCentered<InputPort>({51, y}, m, i));
            label(51, y - 23, 74, ins[i]);
        }
        for (int i = 0; i < 2; i++) {
            float y = 135 + 76 * i;
            addOutput(createOutputCentered<OutputPort>({729, y}, m, i));
            label(729, y - 23, 74, i ? "RIGHT" : "LEFT", true);
        }
        auto *screen = new PassiveDisplay;
        screen->box = {{102, 50}, {246, 246}};
        screen->emission = [this, m](NVGcontext *vg, math::Vec) {
            std::string text = "FM-1";
            if (m) {
                std::lock_guard<std::mutex> g(m->lock);
                text = m->status;
                frame = m->pixels;
            }
            if (m) {
                int t = m->learning;
                if (t == -2)
                    text = "Click a button or encoder";
                else if (t >= 0 && t < Device::targets)
                    text = targetNames[t] + (Device::encoder(t) ? " - send CC" : " - send note or CC");
            }
            if (!text.empty()) {
                nvgFontFaceId(vg, APP->window->uiFont->handle);
                nvgFontSize(vg, 13);
                nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, nvgRGB(230, 230, 230));
                nvgText(vg, 123, 123, text.c_str(), nullptr);
                return;
            }
            for (size_t i = 0; i < frame.size(); ++i) {
                auto p = frame[i];
                rgba[i * 4] = (p >> 11) * 255 / 31;
                rgba[i * 4 + 1] = ((p >> 5) & 63) * 255 / 63;
                rgba[i * 4 + 2] = (p & 31) * 255 / 31;
                rgba[i * 4 + 3] = 255;
            }
            if (image <= 0)
                image = nvgCreateImageRGBA(vg, 240, 240, NVG_IMAGE_NEAREST, rgba.data());
            else
                nvgUpdateImage(vg, image, rgba.data());
            if (image <= 0)
                return;
            nvgBeginPath(vg);
            nvgRect(vg, 3, 3, 240, 240);
            nvgFillPaint(vg, nvgImagePattern(vg, 3, 3, 240, 240, 0, image, 1));
            nvgFill(vg);
        };
        addChild(screen);
        chrome->addChild(new SectionCard({360, 50}, {318, 81}, K::Cv));
        chrome->addChild(new SectionCard({360, 140}, {318, 95}, K::Input));
        chrome->addChild(new SectionCard({360, 244}, {318, 52}, K::Cv));
        chrome->addChild(new SectionCard({12, 304}, {756, 42}, K::Input));
        const char *names[] = {"SEL", "ALG", "K1", "K2", "K3", "K4", "BANK"};
        const char *buttons[] = {"OCT-", "OCT+", "FX",   "SEL", "ENV", "LFO",  "EDIT",
                                 "GLO",  "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"};
        auto ready = [m] { return m && m->active.load(); };
        for (uint8_t i = 0; i < 7; ++i) {
            float x = 384 + 45 * i;
            label(x, 67, 44, names[i]);
            auto *dial = new RelativeEncoder;
            dial->box.pos = {x - 21, 78};
            dial->enabled = ready;
            dial->turn = [m, i](int n) {
                if (m && !m->controls.full())
                    m->controls.push({2, i, int8_t(clamp(n, -127, 127))});
            };
            targetWidgets[41 + i] = dial;
            targetNames[41 + i] = std::string("Encoder ") + names[i];
            addChild(dial);
        }
        const char *pitches[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        for (uint8_t i = 0; i < 41; ++i) {
            auto *k = new MomentaryKey;
            int n = 53 + i - 14;
            k->text = i < 14 ? buttons[i] : std::string(pitches[n % 12]) + std::to_string(n / 12 - 1);
            k->box.size = {i < 14 ? 42.f : 28.f, 34};
            k->box.pos = i < 14 ? math::Vec(363 + 45 * (i % 7), 147 + 44 * (i / 7))
                                : math::Vec(12 + 28 * (i - 14), 308);
            k->isEnabledFn = ready;
            k->change = [m, i](bool down) {
                if (m && !m->controls.full())
                    m->controls.push({1, i, int8_t(down), 2});
            };
            targetWidgets[i] = k;
            targetNames[i] = k->text;
            addChild(k);
        }
        auto action = [&](int i, const char *text, std::function<void()> fn) {
            auto *b = new PanelButton;
            b->box = {{361.5f + i * 63, 253}, {63, 34}};
            b->text = text;
            b->activate = fn;
            b->isEnabledFn = [m] { return m != nullptr; };
            targetWidgets[48 + i] = b;
            targetNames[48 + i] = i == 3 ? "KEYS" : text;
            if (i == 4)
                learnButton = b;
            addChild(b);
        };
        action(0, "PROJECT", [m] { choose(m, 0); });
        action(1, "FIRMWARE", [m] { choose(m, 1); });
        action(2, "MODULE", [m] {
            if (m)
                dockMenu(createMenu(), m);
        });
        action(3, "KEYS OFF", [this, m] { toggle(m); });
        keyToggle = dynamic_cast<PanelButton *>(children.back());
        action(4, "LEARN", [m] {
            if (m)
                m->learning = m->learning == -1 ? -2 : -1;
        });
    }
    static void choose(Device *m, int which) {
        if (!m)
            return;
        auto id = m->id;
        const char *types[] = {"FM1 Open:fm1", "Firmware:fwsc", "Dock:dock"};
        auto *filters = osdialog_filters_parse(types[which]);
        std::unique_ptr<char, decltype(&std::free)> name(
            osdialog_file(OSDIALOG_OPEN, nullptr, nullptr, filters), std::free);
        osdialog_filters_free(filters);
        if (name)
            if (auto *d = sc::findModule<Device>(id))
                d->load(name.get());
    }
    void toggle(Device *m) {
        if (!m)
            return;
        m->shortcuts = !m->shortcuts;
        releaseKeys();
    }
    void onContextDestroy(const ContextDestroyEvent &e) override {
        if (image > 0)
            nvgDeleteImage(APP->window->vg, image);
        image = -1;
        PanelBase::onContextDestroy(e);
    }
    void releaseKeys() {
        if (auto *m = dynamic_cast<Device *>(module)) {
            for (uint8_t i = 0; i < 24; i++)
                if (pressed[i]) {
                    if (!m->controls.full())
                        m->controls.push({1, i, 0, 4});
                    pressed[i] = false;
                }
        }
    }
    void onLeave(const LeaveEvent &e) override {
        releaseKeys();
        PanelBase::onLeave(e);
    }
    void onHoverKey(const HoverKeyEvent &e) override {
        auto *m = dynamic_cast<Device *>(module);
        if (!m || !m->shortcuts || !m->active) {
            PanelBase::onHoverKey(e);
            return;
        }
        if ((!e.mods || e.action == GLFW_RELEASE) && e.key >= GLFW_KEY_A && e.key <= GLFW_KEY_Z) {
            if (auto *p = std::strchr(keys, e.key)) {
                auto id = uint8_t(p - keys);
                if (e.action == GLFW_RELEASE && !pressed[id])
                    return;
                if (e.action != GLFW_REPEAT && !m->controls.full()) {
                    pressed[id] = e.action == GLFW_PRESS;
                    m->controls.push({1, id, int8_t(pressed[id]), 4});
                }
                e.consume(this);
                return;
            }
        }
        if (e.key >= GLFW_KEY_1 && e.key <= GLFW_KEY_7 && !(e.mods & ~GLFW_MOD_SHIFT)) {
            if (e.action != GLFW_RELEASE && !m->controls.full())
                m->controls.push({2, uint8_t(e.key - GLFW_KEY_1), int8_t(e.mods ? -1 : 1)});
            e.consume(this);
            return;
        }
        PanelBase::onHoverKey(e);
    }
    void appendContextMenu(ui::Menu *menu) override {
        PanelBase::appendContextMenu(menu);
        auto *m = dynamic_cast<Device *>(module);
        if (!m)
            return;
        menu->addChild(createMenuItem("Open FM1 project…", ".fm1", [m] { choose(m, 0); }));
        menu->addChild(createMenuItem("Export FM1 project...", ".fm1", [m] {
            auto s = m->capture();
            if (!s.native || s.package.empty()) {
                osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Open an FM1 project first.");
                return;
            }
            auto *filters = osdialog_filters_parse("FM1 Open:fm1");
            std::unique_ptr<char, decltype(&std::free)> name(
                osdialog_file(OSDIALOG_SAVE, nullptr, "Project.fm1", filters), std::free);
            osdialog_filters_free(filters);
            if (!name)
                return;
            auto path = std::filesystem::u8path(name.get());
            if (path.extension().empty())
                path += ".fm1";
            if (std::filesystem::exists(path) &&
                !osdialog_message(OSDIALOG_WARNING, OSDIALOG_YES_NO, "Replace this project?"))
                return;
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char *>(s.package.data()), s.package.size());
            out.close();
            if (!out)
                osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Project export failed.");
        }));
        menu->addChild(createMenuItem("Load trusted firmware…", ".fwsc", [m] { choose(m, 1); }));
        menu->addChild(createSubmenuItem("Dock modules", "", [m](ui::Menu *sub) { dockMenu(sub, m); }));
        menu->addChild(
            createSubmenuItem("MIDI assignments", "", [this, m](ui::Menu *sub) { mapsMenu(sub, m); }));
        menu->addChild(createCheckMenuItem(
            "Capture keys while hovering", "", [m] { return m->shortcuts.load(); },
            [this, m] { toggle(m); }));
        menu->addChild(createMenuLabel("Z X C V B N M  /  A S D F G H J · panel rows"));
        menu->addChild(createMenuLabel("Q–P notes · 1–7 encoders · Shift reverses"));
        menu->addChild(createSubmenuItem("MIDI input", "",
                                         [m](ui::Menu *sub) { app::appendMidiMenu(sub, &m->midiIn); }));
    }
};
} // namespace fm1
void registerPocketport(rack::Plugin *p) {
    p->addModel(rack::createModel<fm1::Device, fm1::Panel>("Pocketport"));
}
