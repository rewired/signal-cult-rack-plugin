#include <engine/Engine.hpp>
#include <engine/Module.hpp>
#include <engine/ParamQuantity.hpp>
#include <context.hpp>
#include <plugin.hpp>
#include <plugin/Model.hpp>
#include <asset.hpp>
#include <random.hpp>
#include <system.hpp>
#include <settings.hpp>
#include <cassert>
#include <cstdio>
#include <memory>
using namespace rack;
int main(int argc, char** argv) {
    assert(argc == 3);
    asset::systemDir = argv[1];
    asset::userDir = argv[2];
    settings::devMode = true;
    system::init();
    asset::init();
    random::init();
    string::init();
    settings::init();
    plugin::init();
    auto ctx = new Context;
    contextSet(ctx);
    ctx->engine = new engine::Engine;
    ctx->engine->setSampleRate(48000);
    auto check = [](const char* slug, const char* label, int target) {
        auto model = plugin::getModel("SignalCult", slug);
        assert(model);
        std::unique_ptr<engine::Module> m(model->createModule());
        for (size_t i = 0; i < m->params.size(); ++i) {
            auto q = m->getParamQuantity(i);
            if (!q || q->name != label)
                continue;
            assert(q->getMaxValue() == target);
            q->setValue(float(target));
            auto saved = m->paramsToJson();
            std::unique_ptr<engine::Module> copy(model->createModule());
            copy->paramsFromJson(saved);
            json_decref(saved);
            assert(copy->params[i].getValue() == target);
            std::printf("PASS %s %s parameter %zu restored %d\n", slug, label, i, target);
            std::fflush(stdout);
            return;
        }
        assert(false);
    };
    check("HotCathode", "Transformer core", 3);
    check("Tape", "Magnetic response", 1);
    check("FilterRite", "LPDL Classic input", 2);
    contextSet(nullptr);
    delete ctx;
    plugin::destroy();
}
