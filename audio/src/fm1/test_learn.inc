// Exercise the real MIDI queue and routing without a hardware controller.
static bool verifyBindings() {
    fm1::Device d;
    auto send = [&](uint8_t status, uint8_t number, uint8_t value) {
        rack::midi::Message msg;
        msg.bytes = {status, number, value};
        d.midiIn.onMessage(msg);
        d.process({48000, 1.f / 48000, 0});
    };
    for (int t = 0; t < d.targets; t++) {
        d.learning = t;
        send(d.encoder(t) ? 0xb2 : 0x92, t, 70);
        if (d.learning != -1 || !d.mapping[t])
            return false;
    }
    d.active = true;
    for (int t = 0; t < d.targets; t++) {
        if (d.encoder(t)) {
            send(0xb2, t, 75);
            if (d.notes.empty())
                return false;
            auto e = d.notes.shift();
            if (e.kind != 2 || e.id != t - 41 || e.value != 5)
                return false;
            d.mapping[t].fetch_or(d.relativeFlag);
            send(0xb2, t, 127);
            if (d.notes.empty() || d.notes.shift().value != -1)
                return false;
        } else {
            send(0x92, t, 100);
            send(0x82, t, 0);
            if (t < 41) {
                if (d.notes.size() != 2)
                    return false;
                auto a = d.notes.shift(), b = d.notes.shift();
                if (a.id != t || a.kind != 1 || a.value != 1 || b.id != t || b.value != 0)
                    return false;
            } else if (d.hostRequests.exchange(0) != (1u << (t - 48)))
                return false;
        }
    }
    d.learning = 12;
    send(0xb2, 20, 127);
    send(0xb2, 20, 127);
    send(0xb2, 20, 0);
    if (d.notes.size() != 2 || d.notes.shift().value != 1 || d.notes.shift().value != 0)
        return false;
    d.learning = 13;
    send(0xb2, 20, 127);
    if (d.mapping[12] || !d.mapping[13])
        return false;
    send(0x91, 60, 55);
    return d.notes.size() == 1 && d.notes.shift().kind == 0x91;
}
