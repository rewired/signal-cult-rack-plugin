#pragma once
#include "ui.hpp"
#include "passive_display.hpp"

namespace sc::ui::laboratory {
inline void line(NVGcontext *vg, float x, float y, float a, float b, float w, NVGcolor color) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, x, y);
    nvgLineTo(vg, a, b);
    nvgStrokeWidth(vg, w);
    nvgStrokeColor(vg, color);
    nvgStroke(vg);
}
inline void disc(NVGcontext *vg, float x, float y, float r, NVGcolor c) {
    nvgBeginPath(vg);
    nvgCircle(vg, x, y, r);
    nvgFillColor(vg, c);
    nvgFill(vg);
}
inline void label(NVGcontext *vg, float x, float y, const char *t, float size, NVGcolor c,
                  float spacing = .45f) {
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFontSize(vg, size);
    nvgTextLetterSpacing(vg, spacing);
    nvgFillColor(vg, c);
    nvgText(vg, x, y, t, nullptr);
}
// Keep live vector artwork outside the panel framebuffer.
inline float dimming() {
    return std::clamp(1.f - rack::settings::rackBrightness, 0.f, 1.f);
}
struct LaboratoryBrand : PanelBrand {
    std::shared_ptr<rack::window::Font> nameFont, unitFont, face;
    std::string unit;
    LaboratoryBrand(rack::Plugin *p, const char *name, const char *suffix, const char *footer)
        : PanelBrand(p, name, 18, 0, false, footer), unit(suffix) {
        auto load = [&](const char *path) {
            return rack::asset::plugin(p, std::string("res/brand/") + path);
        };
        nameFont = APP->window->loadFont(load("RobotoCondensed-300.ttf"));
        unitFont = APP->window->loadFont(load("RobotoCondensed-100.ttf"));
        face = APP->window->loadFont(brandTitleFontPath(p));
    }
    void drawSeriesMark(NVGcontext *vg, bool inverse) {
        const auto &signet = inverse ? dark : light;
        if (signet)
            drawSignet(vg, *signet, {18, 21}, 34);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
        nvgFontFaceId(vg, (face ? face : APP->window->uiFont)->handle);
        nvgFontSize(vg, 14.f);
        nvgTextLetterSpacing(vg, .25f);
        nvgFillColor(vg, rgbHex(inverse ? 0xf4f3ef : 0x141414));
        float end = nvgText(vg, 47, 26, "lab", nullptr);
        nvgFillColor(vg, inverse ? kSignalCultRed.bright : kSignalCultRed.onLight);
        nvgText(vg, end + 4, 26, "series", nullptr);
    }
    void draw(const DrawArgs &args) override {
        auto vg = args.vg;
        nvgSave(vg);
        drawSeriesMark(vg, rack::settings::preferDarkPanels);
        nvgFillColor(vg, panelGray(20, 244));
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
        nvgFontFaceId(vg, (nameFont ? nameFont : APP->window->uiFont)->handle);
        nvgTextLetterSpacing(vg, .85f);
        nvgFontSize(vg, 18);
        float end = nvgText(vg, 129.2f, 27, title.c_str(), nullptr);
        nvgFontFaceId(vg, (unitFont ? unitFont : APP->window->uiFont)->handle);
        nvgFontSize(vg, 9.8f);
        nvgText(vg, end + 6, 27, unit.c_str(), nullptr);
        nvgFontFaceId(vg, (face ? face : APP->window->uiFont)->handle);
        label(vg, box.size.x / 2, 368, footerText.c_str(), 6.6f, panelGray(72, 195), 1.25f);
        nvgRestore(vg);
    }
    void drawLayer(const DrawArgs &args, int layer) override {
        PanelBrand::drawLayer(args, layer);
        const float dim = dimming();
        if (layer != 1 || !dark || dim <= 0.f)
            return;
        auto *vg = args.vg;
        nvgSave(vg);
        // The inverse artwork stays legible when the light panel itself goes dark.
        const float halo = dim * dim * rack::settings::haloBrightness;
        if (halo > 0.f) {
            nvgGlobalAlpha(vg, halo);
            nvgBeginPath(vg);
            nvgRect(vg, 9, 0, 40, 42);
            nvgFillPaint(vg, nvgRadialGradient(vg, 29, 21, 3, 20, nvgRGBA(255, 65, 78, 140),
                                               nvgRGBA(255, 65, 78, 0)));
            nvgFill(vg);
        }
        nvgGlobalAlpha(vg, .62f * dim * dim);
        drawSeriesMark(vg, true);
        nvgRestore(vg);
    }
};
// Non-CV controls use the same cap geometry and gesture as a CV center.
template <class Base = BaseCenterKnob> struct Encoder : Base {
    using DrawArgs = rack::widget::Widget::DrawArgs;
    CvKnobGeometry geom;
    void draw(const DrawArgs &args) override {
        auto *q = this->getParamQuantity();
        CvKnobVisualState s;
        s.baseNorm = q ? q->getScaledValue() : .5f;
        drawCvKnob(args.vg, geom, s, rack::settings::preferDarkPanels, productAccent(ProductId::Audio));
    }
};
template <class Base = BaseCenterKnob>
inline void addEncoder(rack::app::ModuleWidget &panel, rack::math::Vec pos, rack::engine::Module *m, int id,
                       int size) {
    auto *k = rack::createParam<Encoder<Base>>(pos, m, id);
    k->geom = encoderGeometry(size);
    k->box.size = {k->geom.size, k->geom.size};
    k->box.pos = pos.minus(k->box.size.div(2));
    panel.addParam(k);
}
inline void ticks(NVGcontext *vg, float x, float y, float radius, int steps, NVGcolor c) {
    for (int j = 0; j <= steps; ++j) {
        float t = cvKnobAngle(float(j) / steps);
        float cs = std::cos(t), sn = std::sin(t), r = radius + (j % 5 ? 1.6f : 3.5f);
        line(vg, x + radius * cs, y + radius * sn, x + r * cs, y + r * sn, .72f, c);
    }
}
inline void dial(NVGcontext *vg, float x, float y, float radius, const char *const *hz, bool illuminated = false, bool ice = false) {
    nvgSave(vg);
    nvgTranslate(vg, x, y);
    nvgScale(vg, radius / 74, radius / 74);
    if (!illuminated) {
        disc(vg, 0, 1, 74, gray(8));
        nvgBeginPath(vg);
        nvgCircle(vg, 0, 0, 73);
        nvgFillPaint(vg, nvgLinearGradient(vg, 0, -74, 0, 74, gray(134), gray(40)));
        nvgFill(vg);
        disc(vg, 0, 0, 71, gray(19));
        disc(vg, 0, 0, 69, gray(98));
        disc(vg, 0, 0, 68, gray(9));
    } else {
        nvgGlobalAlpha(vg, 1.f - .32f * dimming());
    }
    nvgBeginPath(vg);
    nvgArc(vg, 0, 0, 49, cvKnobAngle(0) - .025f, cvKnobAngle(1) + .025f, NVG_CW);
    nvgStrokePaint(vg, nvgRadialGradient(vg, 0, 0, 34, 65, rgbHex(ice ? 0xe9fcff : 0xffedb5), rgbHex(ice ? 0x66bfee : 0xe5953e)));
    nvgStrokeWidth(vg, 30);
    nvgStroke(vg);

    for (int j = 0; j <= 96; ++j) {
        float a = cvKnobAngle(j / 96.f), c = std::cos(a), s = std::sin(a);
        float r = j % 12 ? (j % 3 ? 60 : 57) : 54;
        line(vg, r * c, r * s, 63 * c, 63 * s, j % 12 ? .55f : 1.f, rgbHex(ice ? 0x143755 : 0x532c12));
        if (j % 12 == 0) {
            // Inset the end legends so all three digits stay on the illuminated arc.
            float angle = a + (j == 0 ? .17f : j == 96 ? -.17f : 0.f);
            label(vg, 45 * std::cos(angle), 45 * std::sin(angle), hz[j / 12],
                  std::string(hz[j / 12]).size() > 3 ? 6.2f : 7.5f, rgbHex(ice ? 0x132d47 : 0x382012), 0);
        }
    }
    nvgRestore(vg);
}
struct Needle : rack::widget::TransparentWidget {
    bool ice = false;
    std::function<float()> read;
    std::function<const char *const *()> legends;
    std::shared_ptr<rack::window::Font> font;
    void drawLayer(const DrawArgs &args, int layer) override {
        TransparentWidget::drawLayer(args, layer);
        if (layer != 1 || !legends || dimming() <= 0.f)
            return;
        const float r = box.size.x / 2;
        nvgSave(args.vg);
        nvgFontFaceId(args.vg, (font ? font : APP->window->uiFont)->handle);
        dial(args.vg, r, r, r, legends(), true, ice);
        draw(args);
        nvgRestore(args.vg);
    }
    void draw(const DrawArgs &args) override {
        float a = cvKnobAngle(read()), r = box.size.x / 2, c = std::cos(a), s = std::sin(a);
        line(args.vg, r + r * .46f * c, r + r * .46f * s, r + r * .87f * c, r + r * .87f * s, 1.35f,
             rgbHex(0xb22d0d));
    }
};
} // namespace sc::ui::laboratory
