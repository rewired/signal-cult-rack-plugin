#pragma once
#include "controls.hpp"
#include "cv_knob.hpp"

namespace sc::ui {
struct MomentaryKey : PanelButton {
    std::function<void(bool)> change;
    bool held = false;
    void onDragStart(const DragStartEvent &e) override {
        if (e.button == GLFW_MOUSE_BUTTON_LEFT && isEnabled() && change) {
            held = true;
            change(true);
        }
    }
    void onDragEnd(const DragEndEvent &) override {
        if (held && change)
            change(false);
        held = false;
    }
};
struct RelativeEncoder : rack::widget::OpaqueWidget {
    std::function<void(int)> turn;
    std::function<bool()> enabled;
    float phase = -1.5707963f, remainder = 0;
    RelativeEncoder() { box.size = {42, 42}; }
    void advance(int clicks) {
        if (!clicks || !turn || (enabled && !enabled()))
            return;
        phase = std::fmod(phase + clicks * sc::kFullRotation / 24, sc::kFullRotation);
        turn(clicks);
    }
    void draw(const DrawArgs &args) override {
        auto g = encoderGeometry(42);
        drawEncoder(args.vg, 21, g.knobRadius, g.ringRadius, phase, !enabled || enabled());
    }
    void onDragStart(const DragStartEvent &) override { remainder = 0; }
    void dragPixels(float dy, bool fine) {
        // Send only one detent per motion event. Some devices accelerate
        // batched turns. Discard excess whole steps instead of trailing.
        remainder -= dy / (fine ? 36.f : 12.f);
        if (std::abs(remainder) >= 1.f) {
            int direction = remainder > 0 ? 1 : -1;
            remainder = std::fmod(remainder, 1.f);
            advance(direction);
        }
    }
    void onDragMove(const DragMoveEvent &e) override {
        if (e.button == GLFW_MOUSE_BUTTON_LEFT)
            dragPixels(e.mouseDelta.y, APP->window->getMods() & GLFW_MOD_SHIFT);
    }
    void onHoverScroll(const HoverScrollEvent &e) override {
        if (e.scrollDelta.y) {
            advance(e.scrollDelta.y > 0 ? 1 : -1);
            e.consume(this);
        }
    }
};
} // namespace sc::ui
