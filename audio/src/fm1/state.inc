// Included inside Device. Only the worker touches guest memory.
struct State {
    Bytes package, flash;
    std::array<uint8_t, 24> select{};
    bool native = false;
};
State state;
std::mutex stateLock;
std::atomic<bool> snapshot{false}, shortcuts{false};
midi::InputQueue midiIn;
midi::Message inputMessage;
static constexpr size_t flashSize = 1048576;
static constexpr const char *emptyDock = "E3656E5AF384B14DD031D9FB86F397995F6D63F827EEFC4760DCE77ECB52CAF5";
std::string missing;
static Bytes read(const std::string &path) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
    auto n = f.tellg();
    if (n <= 0 || n > 10 * 1024 * 1024)
        return {};
    Bytes b(static_cast<size_t>(n));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char *>(b.data()), n))
        return {};
    return b;
}
State capture() {
    if (active) {
        snapshot = true;
        for (int i = 0; i < 100 && snapshot && active; i++)
            std::this_thread::sleep_for(1ms);
    }
    std::lock_guard<std::mutex> g(stateLock);
    return state;
}
static std::string cache(const std::string &id) { return asset::user("FM1/" + id + ".bin"); }
#include "learn.inc"
#include "portable.inc"
json_t *dataToJson() override {
    auto j = ModuleBase::dataToJson();
    json_object_set_new(j, "midi", midiIn.toJson());
    json_object_set_new(j, "shortcuts", json_boolean(shortcuts.load()));
    saveMaps(j);
    json_object_set_new(j, "portable", json_boolean(portable.load()));
    auto s = capture();
    if (s.native) {
        json_object_set_new(j, "project", json_string(string::toBase64(s.package).c_str()));
        json_object_set_new(j, "storage", json_string(string::toBase64(s.flash).c_str()));
    } else if (!s.package.empty() && s.flash.size() == flashSize) {
        auto all = packed(s);
        auto id = digest(all);
        if (id.size() == 64) {
            if ((portable || waiting) && isDock(s)) {
                json_object_set_new(j, "dockImage", json_string(string::toBase64(all).c_str()));
                json_object_set_new(j, "snapshot", json_string(id.c_str()));
            }
            if (waiting)
                return j;
            auto path = std::filesystem::u8path(cache(id));
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            if (!std::filesystem::exists(path, ec)) {
                auto tmp = path;
                tmp += "." + std::to_string(reinterpret_cast<uintptr_t>(this)) + ".tmp";
                std::ofstream out(tmp, std::ios::binary);
                out.write(reinterpret_cast<const char *>(all.data()), all.size());
                out.close();
                if (out)
                    std::filesystem::rename(tmp, path, ec);
            }
            if (digest(read(cache(id))) == id)
                json_object_set_new(j, "snapshot", json_string(id.c_str()));
            else
                WARN("Cannot write FM-1 snapshot");
        }
    } else if (!missing.empty())
        json_object_set_new(j, "snapshot", json_string(missing.c_str()));
    return j;
}
void dataFromJson(json_t *j) override {
    ModuleBase::dataFromJson(j);
    portable = !json_is_false(json_object_get(j, "portable"));
    loadMaps(j);
    if (auto p = json_object_get(j, "midi"))
        midiIn.fromJson(p);
    shortcuts = json_is_true(json_object_get(j, "shortcuts"));
    auto project = json_object_get(j, "project"), storage = json_object_get(j, "storage");
    if (json_is_string(project) && json_string_length(project) < 6000 && json_is_string(storage) &&
        json_string_length(storage) < 800000) {
        State s;
        s.native = true;
        s.package = string::fromBase64(json_string_value(project));
        s.flash = string::fromBase64(json_string_value(storage));
        start(std::move(s));
        return;
    }
    auto id = json_string_value(json_object_get(j, "snapshot"));
    if (id && std::strlen(id) == 64 && std::strspn(id, "0123456789ABCDEF") == 64) {
        restoreHardware(id, json_object_get(j, "dockImage"));
    }
}
void load(const std::string &path) {
    State s;
    auto ext = string::lowercase(std::filesystem::u8path(path).extension().u8string());
    auto data = read(path);
    if (data.empty()) {
        osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Cannot read file.");
        return;
    }
    if (ext == ".dock") {
        if (waiting)
            return;
        s = capture();
        if (s.native || s.flash.size() != flashSize || digest(s.package) != emptyDock) {
            osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Start the supplied empty Dock 1.1.3 first.");
            return;
        }
        int error = scfm_install(s.flash.data(), data.data(), data.size());
        if (error) {
            const char *why[] = {"", "Invalid ABI 2 module or CRC", "Incompatible slot table",
                                 "Already installed. Hold HOME to select.", "Not enough free plain flash"};
            osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, why[error]);
            return;
        }
        std::copy_n(data.begin() + 12, 24, s.select.begin());
    } else {
        s.native = ext == ".fm1";
        if (s.native) {
            OpenHost check;
            if (!check.init(asset::plugin(pluginInstance, "open.dll"), data, {})) {
                osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, "Invalid FM1 Open project.");
                return;
            }
        }
        s.package = std::move(data);
    }
    start(std::move(s));
}
void start(State s) {
    shutdown();
    controls.clear();
    waiting = false;
    stop = false;
    missing.clear();
    message("Starting instrument");
    {
        std::lock_guard<std::mutex> g(stateLock);
        state = s;
    }
    auto library = asset::plugin(pluginInstance, "open.dll");
    worker = std::thread([this, s = std::move(s), library] {
        try {
            OpenHost host;
            std::unique_ptr<void, decltype(&scfm_free)> m(nullptr, scfm_free);
            if (s.native) {
                if (!host.init(library, s.package, s.flash))
                    return message("Invalid FM1 Open project");
            } else {
                m.reset(scfm_boot(s.package.data(), s.package.size()));
                if (!m)
                    return message("Unsupported firmware");
                if (!s.flash.empty() && !scfm_restore(m.get(), s.flash.data()))
                    return message("Invalid flash");
            }
            resetQueue = true;
            while (resetQueue) {
                if (stop)
                    return;
                std::this_thread::sleep_for(1ms);
            }
            notes.clear();
            run(m.get(), host, s.select);
        } catch (...) {
            active = false;
            message("Emulation error");
        }
    });
}
