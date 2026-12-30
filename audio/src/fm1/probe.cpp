// Isolated development host. Excluded from the combined registration unit.
#include "plugin.cpp"
#include "test_learn.inc"
struct Capture : fm1::Panel {
    using Panel::Panel;
    int tick = 0;
    void step() override {
        Panel::step();
        if (!module)
            return;
        ++tick;
        if (tick == 3) {
            if (!std::getenv("SC_REOPEN"))
                static_cast<fm1::Device *>(module)->load(std::getenv("SC_FM1_PROBE"));
            auto *d = static_cast<fm1::Device *>(module);
            if (std::getenv("SC_ACCEPT_TEST")) {
                bool before = d->waiting && !d->active;
                bool ok = before && d->acceptPortable();
                INFO("Pocketport portable waiting=%d started=%d", int(before), int(ok));
            }
            APP->scene->rackScroll->zoomToModules();
            APP->scene->rackScroll->setZoom(1.f);
            rack::settings::preferDarkPanels = false;
        }
        if (tick == 36 && !std::getenv("SC_REOPEN") && std::getenv("SC_DOCK_TEST"))
            static_cast<fm1::Device *>(module)->load(std::getenv("SC_DOCK_TEST"));
        if (tick == 180 && !std::getenv("SC_REOPEN")) {
            auto *d = static_cast<fm1::Device *>(module);
            for (int t = 0; t < d->targets; t++) {
                rack::widget::EventContext ctx{};
                ButtonEvent e{};
                e.context = &ctx;
                e.action = GLFW_PRESS;
                e.button = GLFW_MOUSE_BUTTON_LEFT;
                e.pos = targetWidgets[t]->box.getCenter();
                if (t == 52)
                    d->learning = t;
                else {
                    d->learning = -2;
                    onButton(e);
                }
                if (d->learning != t)
                    break;
                // The engine-thread queue is tested separately in verifyBindings.
                d->mapping[t] = 1 + 128 * 4 + t + (d->encoder(t) ? 2048 : 0);
                d->learning = -1;
            }
        }
        if (tick == 215) {
            auto *d = static_cast<fm1::Device *>(module);
            int mapped = 0;
            for (int t = 0; t < d->targets; t++)
                mapped += d->mapping[t] == 1 + 128 * 4 + t + (d->encoder(t) ? 2048 : 0);
            INFO("Pocketport bindings %d/53", mapped);
            int keys = 0, dials = 0;
            for (auto *child : children) {
                if (auto *key = dynamic_cast<sc::ui::MomentaryKey *>(child)) {
                    if (keys == 21) {
                        DragStartEvent press{};
                        press.button = GLFW_MOUSE_BUTTON_LEFT;
                        key->onDragStart(press);
                        DragEndEvent end{};
                        end.button = GLFW_MOUSE_BUTTON_LEFT;
                        key->onDragEnd(end);
                    }
                    keys++;
                }
                if (auto *dial = dynamic_cast<sc::ui::RelativeEncoder *>(child)) {
                    if (dials == 2) {
                        dial->advance(1);
                        dial->advance(-1);
                    }
                    dials++;
                }
            }
            rack::widget::EventContext ctx{};
            HoverKeyEvent e{};
            e.context = &ctx;
            e.key = GLFW_KEY_Q;
            e.action = GLFW_PRESS;
            d->shortcuts = true;
            onHoverKey(e);
            auto captured = ctx.consumed;
            e.action = GLFW_RELEASE;
            onHoverKey(e);
            d->shortcuts = false;
            INFO("FM1 controls %d keys %d dials capture %d", keys, dials, int(captured));
        }
        if (tick == 285) {
            auto *d = static_cast<fm1::Device *>(module);
            if (!std::getenv("SC_REOPEN")) {
                auto *patch = json_object();
                json_object_set_new(patch, "version", json_string("2.6.6"));
                auto *a = json_array();
                auto *item = d->toJson();
                json_object_set_new(item, "pos", json_pack("[ii]", 0, 0));
                json_array_append_new(a, item);
                json_object_set_new(patch, "modules", a);
                json_object_set_new(patch, "cables", json_array());
                json_dump_file(patch, rack::asset::user("restore.json").c_str(), 0);
                auto dir = rack::asset::user("fixture");
                std::filesystem::create_directories(std::filesystem::u8path(dir));
                json_dump_file(patch, (dir + "/patch.json").c_str(), 0);
                rack::system::archiveDirectory(rack::asset::user("restore.vcv"), dir);
                json_decref(patch);
            }
        }
        if (tick == 290 || tick == 315) {
            GLint v[4];
            glGetIntegerv(GL_VIEWPORT, v);
            std::vector<char> buf(v[2] * v[3] * 4);
            glReadBuffer(GL_FRONT);
            glReadPixels(0, 0, v[2], v[3], GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
            glReadBuffer(GL_BACK);
            std::ofstream out(rack::asset::user(tick == 290 ? "light.rgba" : "dark.rgba"), std::ios::binary);
            out.write(buf.data(), buf.size());
            INFO("FM1 capture %d x %d", v[2], v[3]);
            rack::settings::preferDarkPanels = true;
        }
        if (tick == 330)
            APP->window->close();
    }
};
extern "C" __declspec(dllexport) void init(rack::Plugin *p) {
    pluginInstance = p;

    auto path = std::getenv("SC_FM1_PROBE");
    if (!path)
        return registerPocketport(p);
    p->addModel(rack::createModel<fm1::Device, Capture>("Pocketport"));
    if (std::getenv("SC_REOPEN"))
        return;
    INFO("Pocketport MIDI routing %s", verifyBindings() ? "PASS" : "FAIL");
    auto d = std::make_unique<fm1::Device>();
    d->inputs[0].channels = d->inputs[1].channels = d->inputs[2].channels = 1;
    d->inputs[2].setVoltage(9.f);
    d->load(path);
    float peaks[2]{}, midiPeak = 0;
    int frame = 0;
    for (int block = 0; block < 500; block++) {
        if (block == 100 && std::getenv("SC_DOCK_TEST"))
            d->load(std::getenv("SC_DOCK_TEST"));
        if (block == 225) {
            auto j = d->dataToJson();
            INFO("Saved %s", json_object_get(j, "project")    ? "FM1"
                             : json_object_get(j, "snapshot") ? "flash"
                                                              : "NOTHING");
            d->dataFromJson(j);
            json_decref(j);
        }
        if (block == 382 || block == 405) {
            rack::midi::Message msg;
            msg.bytes = {uint8_t(block == 382 ? 0x90 : 0x80), 64, 100};
            d->midiIn.onMessage(msg);
        }
        d->inputs[1].setVoltage(block >= 420 && block < 475 ? 10.f : 0.f);
        for (int i = 0; i < 480; i++) {
            d->process({48000, 1.f / 48000, frame++});
            if (block >= 382 && block < 405)
                midiPeak = std::max(midiPeak, std::abs(d->outputs[0].getVoltage()));
            if (block >= 420)
                for (int j = 0; j < 2; j++)
                    peaks[j] = std::max(peaks[j], std::abs(d->outputs[j].getVoltage()));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    d->shutdown();
    int lit = 0;
    for (auto x : d->pixels)
        lit += x != d->pixels[0];
    INFO("FM1 MIDI peak %.6f", midiPeak);
    INFO("FM1 probe: LCD %d, L %.5f V, R %.5f V, status %s", lit, peaks[0], peaks[1], d->status.c_str());
}
