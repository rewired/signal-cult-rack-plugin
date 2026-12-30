#include "host.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#include <bcrypt.h>
#include <cstring>
#include <filesystem>

namespace fm1 {
// Ordinary Sleep(1) can take a full Windows timer tick. Keep timing local
// to this worker, without changing the system timer or blocking Rack.
RenderTimer::RenderTimer() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                  TIMER_MODIFY_STATE | SYNCHRONIZE);
}
RenderTimer::~RenderTimer() {
    if (timer)
        CloseHandle(timer);
}
void RenderTimer::wait() {
    LARGE_INTEGER delay;
    delay.QuadPart = -10000; // relative, 1 ms in 100 ns units
    if (timer && SetWaitableTimer(timer, &delay, 0, nullptr, nullptr, FALSE))
        WaitForSingleObject(timer, 10);
    else
        Sleep(1);
}

std::string digest(const Bytes &data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
        return {};
    uint8_t hash[32];
    BCRYPT_HASH_HANDLE h = nullptr;
    auto failed = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) ||
                  BCryptHashData(h, const_cast<PUCHAR>(data.data()), ULONG(data.size()), 0) ||
                  BCryptFinishHash(h, hash, sizeof hash, 0);
    if (h)
        BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (failed)
        return {};
    std::string out;
    for (auto byte : hash) {
        out += "0123456789ABCDEF"[byte >> 4];
        out += "0123456789ABCDEF"[byte & 15];
    }
    return out;
}
// The simulator uses C globals. Each worker needs its own Windows module mapping.
bool OpenHost::init(const std::string &library, const Bytes &project, const Bytes &state) {
    if (project.size() != 4048 && project.size() != 4064 && project.size() != 4264)
        return false;
    auto source = std::filesystem::u8path(library);
    auto dest = source.parent_path() /
                (L"open-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(GetCurrentThreadId()) + L"-" + std::to_wstring(GetTickCount64()) + L".dll");
    if (!CopyFileW(source.c_str(), dest.c_str(), TRUE))
        return false;
    path = dest.wstring();
    auto dll = LoadLibraryW(path.c_str());
    handle = dll;
    if (!dll)
        return false;
#define GET(field, symbol)                                                                                   \
    if (!(field = reinterpret_cast<decltype(field)>(GetProcAddress(dll, #symbol))))                          \
    return false
    GET(boot, sim_boot);
    GET(file, sim_file);
    GET(flash, sim_flash);
    GET(size, sc_flash_size);
    GET(render, sim_render);
    GET(pixels, sim_pixels);
    GET(projectIn, sim_import);
    GET(projectOut, sim_export);
    GET(control, sim_control);
    GET(midi, sim_midi);
#undef GET
    if (!state.empty()) {
        if (state.size() != size())
            return false;
        std::memcpy(flash(), state.data(), state.size());
    }
    boot(state.empty() ? 1 : 0);
    std::memcpy(file(), project.data(), project.size());
    return projectIn(unsigned(project.size())) == 0;
}
OpenHost::~OpenHost() {
    if (handle)
        FreeLibrary(static_cast<HMODULE>(handle));
    if (!path.empty())
        DeleteFileW(path.c_str());
}
} // namespace fm1
