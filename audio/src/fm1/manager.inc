static void dockMenu(ui::Menu *menu, Device *m) {
    auto s = m->capture();
    std::array<Slot, 32> list{};
    int count = Device::slots(s, list);
    if (count < 0) {
        menu->addChild(createMenuLabel("Requires Dock 1.1.3 Empty"));
        menu->addChild(createMenuItem("Load firmware...", ".fwsc", [m] { choose(m, 1); }));
        return;
    }
    int used = 0;
    for (int i = 0; i < count; i++)
        used += ((list[i].size + 4095) / 4096) * 4;
    menu->addChild(createMenuLabel(string::f("Dock   %d / 32 slots   %d KiB free", count, 296 - used)));
    if (m->waiting) {
        menu->addChild(createMenuLabel("Embedded firmware and modules"));
        menu->addChild(createMenuItem("Trust and start this Dock...", "", [m] {
            if (osdialog_message(OSDIALOG_WARNING, OSDIALOG_YES_NO,
                                 "Run the embedded guest code inside Rack? Only continue if you trust the "
                                 "source of this patch."))
                m->acceptPortable();
        }));
    } else {
        menu->addChild(createMenuItem("Install module...", ".dock", [m] { choose(m, 2); }));
        menu->addChild(createCheckMenuItem(
            "Embed Dock in Rack patch", "", [m] { return m->portable.load(); },
            [m] { m->portable = !m->portable; }));
        menu->addChild(
            createMenuLabel(m->portable ? "Includes firmware, modules and presets" : "Local snapshot only"));
    }
    for (int i = 0; i < count; i++) {
        Slot slot = list[i];
        auto info = string::f("v%u   %u KiB", slot.version, 4 * ((slot.size + 4095) / 4096));
        if (m->waiting) {
            menu->addChild(createMenuLabel(slot.label() + "   " + info));
            continue;
        }
        menu->addChild(createSubmenuItem(slot.label(), info, [m, slot](ui::Menu *sub) {
            sub->addChild(createMenuItem(
                "Start instrument", "", [m, slot] { m->pickSlot(slot); }, (slot.flags & 0xf800) != 0));
            sub->addChild(createMenuItem("Replace...", "", [m, slot] { m->editSlot(slot, true); }));
            sub->addChild(createMenuItem("Remove...", "", [m, slot] { m->editSlot(slot, false); }));
        }));
    }
}
