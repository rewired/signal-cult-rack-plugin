// Keys 0..40, encoders 41..47, host actions 48..52.
// A source is a channel-specific note or CC. Zero is reserved for unbound.
static constexpr int targets = 53, relativeFlag = 8192;
static bool encoder(int t) { return t >= 41 && t < 48; }
std::array<std::atomic<int>, targets> mapping{};
std::atomic<int> learning{-1}; // -2 selects a panel target, -1 idle.
std::atomic<unsigned> hostRequests{0};
int lastMap[targets]{}, lastValue[targets]{};
bool downMidi[targets]{};
std::atomic<int> motion[7]{};
void saveMaps(json_t *j) {
    auto a = json_array();
    for (auto &src : mapping)
        json_array_append_new(a, json_integer(src.load()));
    json_object_set_new(j, "midiBindings", a);
}
void loadMaps(json_t *j) {
    learning = -1;
    hostRequests = 0;
    auto a = json_object_get(j, "midiBindings");
    for (int t = 0; t < targets; t++) {
        auto v = json_integer_value(json_array_get(a, t));
        int code = int(v) & (relativeFlag - 1);
        bool valid = v >= 1 && v <= relativeFlag + 4096 && code >= 1 && code <= 4096;
        if (encoder(t))
            valid = valid && code > 2048;
        else
            valid = valid && v < relativeFlag;
        for (int k = 0; k < t && valid; k++)
            if ((mapping[k].load() & (relativeFlag - 1)) == code)
                valid = false;
        mapping[t] = valid ? int(v) : 0;
    }
}
static std::string sourceLabel(int binding) {
    if (!binding)
        return "Unassigned";
    int src = (binding & (relativeFlag - 1)) - 1;
    return string::f("Ch %d   %s %d", 1 + ((src >> 7) & 15), src >= 2048 ? "CC" : "Note", src & 127);
}
// Engine thread only. Release buttons whose assignment changed while held.
void reconcile() {
    for (int t = 0; t < targets; t++) {
        int next = mapping[t];
        if (lastMap[t] == next)
            continue;
        if (downMidi[t] && t < 41 && active) {
            if (notes.full())
                continue;
            notes.push({1, uint8_t(t), 0});
        }
        lastMap[t] = next;
        lastValue[t] = -1;
        downMidi[t] = false;
    }
}
bool route(uint8_t status, uint8_t number, uint8_t value) {
    int op = status >> 4;
    if ((op != 8 && op != 9 && op != 11) || number > 127 || value > 127)
        return false;
    bool cc = op == 11;
    int src = 1 + (cc ? 2048 : 0) + (status & 15) * 128 + number;
    int t = learning.load();
    if (t >= 0 && t < targets && (cc || (op == 9 && value && !encoder(t))) &&
        learning.compare_exchange_strong(t, -1)) {
        for (auto &old : mapping)
            if ((old.load() & (relativeFlag - 1)) == src)
                old = 0;
        mapping[t] = src;
        reconcile();
        lastValue[t] = value;
        return true;
    }
    for (t = 0; t < targets; t++) {
        int code = mapping[t];
        if ((code & (relativeFlag - 1)) != src)
            continue;
        if (encoder(t)) {
            int delta = 0;
            if (code & relativeFlag)
                delta = value == 64 ? 0 : value < 64 ? value : int(value) - 128;
            else if (lastValue[t] >= 0)
                delta = int(value) - lastValue[t];
            lastValue[t] = value;
            if (delta && active && !notes.full()) {
                notes.push({2, uint8_t(t - 41), int8_t(delta)});
                motion[t - 41].fetch_add(delta);
            }
        } else {
            bool pressed = cc ? value >= 64 : op == 9 && value != 0;
            if (pressed != downMidi[t]) {
                if (t >= 48) {
                    if (pressed)
                        hostRequests.fetch_or(1u << (t - 48));
                } else if (active && !notes.full())
                    notes.push({1, uint8_t(t), int8_t(pressed)});
                downMidi[t] = pressed;
            }
        }
        return true;
    }
    return false;
}
