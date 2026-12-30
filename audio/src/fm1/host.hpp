#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace fm1 {
using Bytes = std::vector<uint8_t>;
std::string digest(const Bytes &);
struct RenderTimer {
    void *timer;
    RenderTimer();
    RenderTimer(const RenderTimer &) = delete;
    RenderTimer &operator=(const RenderTimer &) = delete;
    ~RenderTimer();
    void wait();
};
struct OpenHost {
    std::wstring path;
    void *handle = nullptr;
    void (*boot)(unsigned);
    uint8_t *(*file)();
    uint8_t *(*flash)();
    unsigned (*size)();
    const float *(*render)();
    const uint16_t *(*pixels)();
    int (*projectIn)(unsigned);
    int (*projectOut)();
    void (*control)(unsigned, unsigned, int);
    int (*midi)(unsigned);
    bool init(const std::string &, const Bytes &, const Bytes &);
    ~OpenHost();
};
} // namespace fm1
