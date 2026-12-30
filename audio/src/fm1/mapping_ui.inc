std::array<widget::Widget *, Device::targets> targetWidgets{};
std::array<std::string, Device::targets> targetNames;
sc::ui::PanelButton *learnButton = nullptr;
void bindingMenu(ui::Menu *menu, Device *m, int t) {
    int binding = m->mapping[t];
    menu->addChild(createMenuLabel(targetNames[t] + "   " + Device::sourceLabel(binding)));
    menu->addChild(createMenuItem(Device::encoder(t) ? "Learn MIDI CC" : "Learn MIDI note or CC", "",
                                  [m, t] { m->learning = t; }));
    if (Device::encoder(t) && binding) {
        menu->addChild(createCheckMenuItem(
            "Relative CC (1 / 127)", "", [m, t] { return bool(m->mapping[t].load() & Device::relativeFlag); },
            [m, t] {
                if (m->mapping[t])
                    m->mapping[t].fetch_xor(Device::relativeFlag);
            }));
    }
    if (binding)
        menu->addChild(createMenuItem("Forget mapping", "", [m, t] {
            m->mapping[t] = 0;
            m->learning = -1;
        }));
    if (m->learning != -1)
        menu->addChild(createMenuItem("Cancel MIDI learn", "", [m] { m->learning = -1; }));
    menu->addChild(
        createSubmenuItem("MIDI input", "", [m](ui::Menu *sub) { app::appendMidiMenu(sub, &m->midiIn); }));
}
void onButton(const ButtonEvent &e) override {
    auto *m = dynamic_cast<Device *>(module);
    if (m && e.action == GLFW_PRESS) {
        for (int i = 0; i < Device::targets; i++) {
            if (!targetWidgets[i] || !targetWidgets[i]->box.contains(e.pos))
                continue;
            if (e.button == GLFW_MOUSE_BUTTON_RIGHT) {
                bindingMenu(createMenu(), m, i);
                e.consume(this);
                return;
            }
            if (e.button == GLFW_MOUSE_BUTTON_LEFT && i != 52 && m->learning != -1) {
                m->learning = i;
                e.consume(nullptr);
                return;
            }
        }
    }
    PanelBase::onButton(e);
}
void mapsMenu(ui::Menu *menu, Device *m) {
    int count = 0;
    for (int i = 0; i < Device::targets; i++) {
        int binding = m->mapping[i];
        if (!binding)
            continue;
        ++count;
        menu->addChild(createSubmenuItem(targetNames[i], Device::sourceLabel(binding),
                                         [this, m, i](ui::Menu *sub) { bindingMenu(sub, m, i); }));
    }
    if (!count)
        menu->addChild(createMenuLabel("Press LEARN, then click a control"));
    else
        menu->addChild(createMenuItem("Clear all mappings...", "", [m] {
            if (osdialog_message(OSDIALOG_WARNING, OSDIALOG_YES_NO,
                                 "Clear this device's MIDI assignments?")) {
                m->learning = -1;
                for (auto &binding : m->mapping)
                    binding = 0;
            }
        }));
}
