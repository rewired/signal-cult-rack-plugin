#pragma once
#include <rack.hpp>
#include <cstdio>

namespace hot {
// 45 x 16 mm envelope. Two phosphor plates at 17 mm pitch, eleven active leads.
struct Glass {
    NVGcontext* vg;
    static NVGcolor color(unsigned rgb, int a = 255) {
        return nvgRGBA(rgb >> 16, (rgb >> 8) & 255, rgb & 255, a);
    }
    void rect(float x, float y, float w, float h, float r, NVGcolor c) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, w, h, r);
        nvgFillColor(vg, c);
        nvgFill(vg);
    }
    void fade(float x, float y, float w, float h, float r, NVGcolor a, NVGcolor b) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, w, h, r);
        nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + h, a, b));
        nvgFill(vg);
    }
    void line(float x, float y, float u, float v, NVGcolor c, float w = .7f) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x, y);
        nvgLineTo(vg, u, v);
        nvgStrokeWidth(vg, w);
        nvgStrokeColor(vg, c);
        nvgStroke(vg);
    }
    void text(float x, float y, float size, const char* str, NVGcolor c) {
        nvgFontSize(vg, size);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, c);
        nvgText(vg, x, y, str, nullptr);
    }
    bool font() {
        auto face = APP->window->loadFont(rack::asset::system("res/fonts/ShareTechMono-Regular.ttf"));
        if (!face)
            return false;
        nvgFontFaceId(vg, face->handle);
        return true;
    }
    void body() {
        fade(3, 3, 240, 178, 4, color(0x192527), color(0x0b1214));
        for (int s : {0, 1}) {
            float x = s ? 227 : 19;
            for (int y : {18, 165}) {
                rect(x - 5, y - 5, 10, 10, 5, color(0x826b41));
                rect(x - 4, y - 4, 8, 8, 4, color(0x080c0e));
            }
        }
        for (int n : {0, 1, 3, 6, 7, 8, 9, 10, 13, 15, 16}) {
            float x = 123 + (n - 8) * 9.6f;
            float dx = (n - 8) * 2.1f;
            line(x, 130, x + dx, 148, color(0x405045), 1.8f);
            line(x + dx, 148, x + dx, 164, color(0x405045), 1.8f);
            rect(x - 3.1f, 126, 6.2f, 11, 2, color(0xba9354));
            fade(x - 1.6f, 99, 3.2f, 35, .6f, color(0x545c60), color(0xe4ded2));
            line(x - 1, 123, x - 1, 132, color(0xffffff, 180));
            fade(x + dx - 2, 153, 4, 10, .5f, color(0xada99c), color(0x5e625d));
            rect(x + dx - 2, 155, 4, 6, 0, color(0x312c29));
        }
        rect(10, 43, 226, 79, 6, color(0, 170));
        fade(13, 37, 220, 79, 4, color(0x9b9e99), color(0x40484b));
        rect(14, 38, 218, 76, 3, color(0x11151a));
        fade(16, 40, 214, 71, 3, color(0x343b3c), color(0x0b1014));
        rect(19, 43, 208, 65, 2, color(0x0b1014));
        for (int x : {31, 215}) {
            rect(x - 7, 50, 14, 53, 4, color(0x272d2d));
            for (int y : {57, 96}) {
                rect(x - 3, y - 3, 6, 6, 3, color(0x666861));
                rect(x - 2, y - 2, 4, 4, 2, color(0x12171a));
            }
        }
        for (int x : {81, 165}) {
            for (int n = -4; n <= 4; n++) {
                line(x + n * 4, 51, x + n * 4, 102, color(0x68665c), 1);
                line(x + n * 4, 102, x + n * 5, 108, color(0x70695e), 1);
            }
            fade(x - 24, 53, 48, 47, 2, color(0x99978c), color(0x41494b));
            rect(x - 22, 55, 44, 43, 1, color(0x111617));
            rect(x - 19, 58, 38, 37, 0, color(0x455b52));
        }
        for (int y : {61, 87}) {
            rect(108, y, 30, 4, 1, color(0x737572));
            rect(112, y - 1, 22, 6, 1, color(0x222729));
        }
        fade(119, 56, 8, 42, 1, color(0xaaa79c), color(0x474848));
        rect(116, 73, 14, 7, 1, color(0x8c8981));
        rect(120, 74, 6, 5, 1, color(0x393e3d));
        if (font()) {
            text(123, 19, 10, "6P1   /   TWIN TRIODE", color(0xc3cbc2));
            text(123, 173, 8, "DIRECTLY HEATED     /     0.7 V", color(0x9ca99e));
        }
        for (float y : {190.f, 247.f})
            line(14, y, 232, y, color(0x808886, 75));
        line(123, 200, 123, 238, color(0x808886, 75));
    }

    void light(float left, float right, float supply, float bias, float load) {
        if (!font())
            return;
        auto ink = sc::surfacePalette(true).panelInk;
        auto accent = sc::displayAccent(sc::productAccent(sc::ProductId::Audio));
        char str[32];
        for (int i = 0; i < 2; ++i) {
            float x = i ? 165 : 81, u = i ? right : left;
            float power = std::clamp(1 - std::exp(-.066f * u), 0.f, 1.f);
            nvgBeginPath(vg);
            nvgRect(vg, x - 53, 25, 106, 103);
            nvgFillPaint(vg, nvgRadialGradient(vg, x, 76, 8, 52, color(0x14ffd6, int(136 * power)),
                                               color(0x00cbdc, 0)));
            nvgFill(vg);
            fade(x - 19, 58, 38, 37, 1, color(0x47fce2, int(255 * power)), color(0x05bcb8, int(255 * power)));
            for (int n = -9; n <= 9; n++) {
                line(x + n * 2, 56, x + n * 2, 97, color(0x041c1c, 125), .48f);
                line(x - 21, 76 + n * 2, x + 21, 76 + n * 2, color(0x041c1c, 120), .45f);
            }
            for (int n : {-1, 1})
                line(x + n * 13, 55, x + n * 13, 99, color(0xa6c6ba, 115), .8f);
            float mid = i ? 180 : 66;
            text(mid, 203, 9, i ? "ANODE B" : "ANODE A", ink);
            std::snprintf(str, sizeof(str), "%.1f uA", u);
            text(mid, 219, 16, str, accent);
            for (int n = 0; n < 21; ++n)
                rect(mid - 41 + n * 4, 232, 2.7f, 5, 0, n < u * .525f ? accent : color(0x343b3a));
        }
        for (int y : {72, 79})
            line(29, y, 217, y, color(0xf3edc5, 115), .45f);
        fade(15, 39, 216, 28, 3, color(0xc4e4ff, 41), color(0xffffff, 0));
        line(22, 40, 220, 40, color(0xfafdf9, 125));
        line(21, 109, 225, 109, color(0xffffff, 42));
        const char* names[] = {"SUPPLY", "BIAS", "LOAD"};
        for (int i = 0; i < 3; i++) {
            float x = 46 + 77 * i;
            text(x, 262, 9, names[i], ink);
            if (i == 2)
                std::snprintf(str, sizeof(str), "%.0f k", load);
            else
                std::snprintf(str, sizeof(str), i ? "%.2f V" : "%.1f V", i ? bias : supply);
            text(x, 281, 13, str, ink);
        }
    }
};
} // namespace hot
