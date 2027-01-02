#include <engine/Engine.hpp>
#undef PRIVATE
#include "../src/tape/plugin.cpp"
#include <cassert>

double take(bool dynamic, bool magnetic) {
    tape::Tape m;
    m.onSampleRateChange({48000, 1.f / 48000});
    assert(m.params[tape::Response].getValue() == 0);
    m.params[tape::Response].setValue(dynamic);
    m.params[tape::Magnetic].setValue(magnetic);
    m.params[tape::Play].setValue(1);
    m.params[tape::Record].setValue(1);
    m.params[tape::Length].setValue(0);
    m.inputs[tape::Left].channels = 1;
    m.outputs[tape::LoopL].channels = 1;
    double energy = 0;
    for (int i = 0; i < 110000; i++) {
        if (i == 48000)
            m.params[tape::Record].setValue(0);
        m.inputs[tape::Left].setVoltage(i < 48000 ? 4 * std::sin(i * .46) : 0);
        m.process({48000, 1.f / 48000, i});
        double y = m.outputs[tape::LoopL].getVoltage();
        assert(std::isfinite(y));
        if (i >= 48000)
            energy += y * y;
    }
    assert(m.deck.model.dynamic == dynamic && energy > 1);
    return energy;
}
int main() {
    rack::Context ctx;
    ctx.engine = new rack::engine::Engine;
    rack::contextSet(&ctx);
    assert(take(true, true) < .99 * take(false, true));
    assert(take(true, false) == take(false, false));
    rack::contextSet(nullptr);
}
