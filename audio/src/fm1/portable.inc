// Hardware state is executable. Only the pinned Empty Dock is portable.
// A local, byte-identical cache entry is the receipt for a trusted load.
std::atomic<bool> portable{true}, waiting{false};
static bool isDock(const State &s) {
    return !s.native && s.flash.size() == flashSize && digest(s.package) == emptyDock;
}
static Bytes packed(const State &s) {
    Bytes b(s.select.begin(), s.select.end());
    b.insert(b.end(), s.flash.begin(), s.flash.end());
    b.insert(b.end(), s.package.begin(), s.package.end());
    return b;
}
static State unpack(const Bytes &b) {
    State s;
    if (b.size() <= 24 + flashSize)
        return s;
    std::copy_n(b.begin(), 24, s.select.begin());
    s.flash.assign(b.begin() + 24, b.begin() + 24 + flashSize);
    s.package.assign(b.begin() + 24 + flashSize, b.end());
    return s;
}
static int slots(const State &s, std::array<Slot, 32> &out) {
    return isDock(s) ? scfm_slots(s.flash.data(), out.data()) : -1;
}
bool acceptPortable() {
    if (!waiting)
        return false;
    auto s = capture();
    std::array<Slot, 32> list{};
    if (slots(s, list) < 0)
        return false;
    start(std::move(s));
    return true;
}
void restoreHardware(const std::string &id, json_t *embedded) {
    auto local = read(cache(id));
    if (local.size() > 24 + flashSize && digest(local) == id) {
        start(unpack(local));
        return;
    }
    shutdown();
    missing = id;
    State next;
    if (json_is_string(embedded) && json_string_length(embedded) == 4 * ((24 + flashSize + 611118 + 2) / 3)) {
        auto data = string::fromBase64(json_string_value(embedded));
        if (digest(data) == id) {
            auto s = unpack(data);
            std::array<Slot, 32> list{};
            if (slots(s, list) >= 0)
                next = std::move(s);
        }
    }
    bool ready = !next.package.empty();
    {
        std::lock_guard<std::mutex> g(stateLock);
        state = std::move(next);
    }
    waiting = ready;
    message(ready      ? "Embedded Dock - click MODULE"
            : embedded ? "Invalid embedded Dock"
                       : "Local snapshot missing");
}
void editSlot(Slot slot, bool replace) {
    if (waiting)
        return;
    Bytes replacement;
    if (replace) {
        auto *filters = osdialog_filters_parse("Dock:dock");
        std::unique_ptr<char, decltype(&std::free)> name(
            osdialog_file(OSDIALOG_OPEN, nullptr, nullptr, filters), std::free);
        osdialog_filters_free(filters);
        if (!name)
            return;
        replacement = read(name.get());
        if (replacement.empty()) {
            osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Cannot read replacement.");
            return;
        }
    }
    auto prompt =
        (replace ? "Replace " : "Remove ") + slot.label() + " and restart Dock? Save your sound first.";
    if (!osdialog_message(OSDIALOG_WARNING, OSDIALOG_YES_NO, prompt.c_str()))
        return;
    auto s = capture();
    if (!isDock(s))
        return;
    int err = scfm_change(s.flash.data(), slot.name.data(), replace ? replacement.data() : nullptr,
                          replacement.size());
    if (err) {
        osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK,
                         err == 5   ? "Replacement must have the same module name."
                         : err == 4 ? "Not enough space."
                                    : "Invalid module or flash table. Nothing changed.");
        return;
    }
    if (replace)
        s.select = slot.name;
    else if (s.select == slot.name)
        s.select.fill(0);
    start(std::move(s));
}
void pickSlot(const Slot &slot) {
    if (waiting)
        return;
    auto s = capture();
    std::array<Slot, 32> list{};
    int n = slots(s, list);
    for (int i = 0; i < n; ++i)
        if (list[i].name == slot.name) {
            s.select = slot.name;
            start(std::move(s));
            return;
        }
}
