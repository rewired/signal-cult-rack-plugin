#include "plugin.cpp"

extern "C" __declspec(dllexport) void init(rack::Plugin *p) {
    pluginInstance = p;
    registerPocketport(p);
}
