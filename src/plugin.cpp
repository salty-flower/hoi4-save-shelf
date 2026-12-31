#include "shelf.hpp"
#include "history.hpp"
#include "titles.hpp"
#include <mutex>
#include <shlobj.h>
#ifndef SHELF_TEST
#include <MinHook.h>
#endif
using namespace shelf;
namespace {
using i64 = int64_t;
struct Io {
    u32 version = 0;
    void *opaque = nullptr;
    i64 (*read)(Io *, void *, u64);
    i64 (*write)(Io *, const void *, u64);
    int (*seek)(Io *, u64);
    i64 (*tell)(Io *);
    i64 (*length)(Io *);
    Io *(*duplicate)(Io *);
    int (*flush)(Io *);
    void (*destroy)(Io *);
};

// A single stored ZIP entry. Only its directory and headers exist uncompressed.
// PhysFS handles enumeration and relative seeks in the original .hoi4 payload.
struct View {
    Entry a;
    Bytes front, back;
    u64 size;
    explicit View(Entry entry, std::string title = {}) : a(std::move(entry)) {
        const auto &h = a->h;
        if (title.empty())
            title = h.name;
        auto n = title.size();
        WORD date = 33, time = 0;
        FILETIME local{};
        if (FileTimeToLocalFileTime(&h.time, &local))
            FileTimeToDosDateTime(&local, &date, &time);
        auto put = [](Bytes &b, u32 v, int len = 2) {
            for (int i = 0; i < len; i++)
                b.push_back((v >> (8 * i)) & 255);
        };
        for (auto b : {&front, &back}) {
            bool central = b == &back;
            put(*b, central ? 0x02014b50 : 0x04034b50, 4);
            if (central)
                put(*b, 20);
            put(*b, 20);
            put(*b, 0x800);
            put(*b, 0);
            put(*b, time);
            put(*b, date);
            put(*b, h.checksum, 4);
            put(*b, h.size, 4);
            put(*b, h.size, 4);
            put(*b, n);
            put(*b, 0);
            if (central)
                b->resize(b->size() + 14);
            b->insert(b->end(), title.begin(), title.end());
        }
        auto central = back.size();
        put(back, 0x06054b50, 4);
        put(back, 0, 4);
        put(back, 1);
        put(back, 1);
        put(back, central, 4);
        put(back, front.size() + h.size, 4);
        put(back, 0);
        size = front.size() + h.size + back.size();
    }
};
struct Stream : Io {
    std::shared_ptr<View> view;
    u64 pos = 0;
    size_t current = SIZE_MAX;
    Bytes bytes;
    explicit Stream(std::shared_ptr<View> data) : view(std::move(data)) {
        read = [](Io *obj, void *dest, u64 n) -> i64 {
            try {
                auto &s = *static_cast<Stream *>(obj);
                auto &v = *s.view;
                n = std::min(n, v.size - s.pos);
                u64 got = 0;
                while (got < n) {
                    const Bytes *src;
                    size_t offset;
                    if (s.pos < v.front.size()) {
                        src = &v.front;
                        offset = s.pos;
                    } else if (s.pos >= v.front.size() + v.a->h.size) {
                        src = &v.back;
                        offset = s.pos - v.front.size() - v.a->h.size;
                    } else {
                        auto p = s.pos - v.front.size();
                        size_t index = p / chunk;
                        if (index != s.current) {
                            s.bytes = v.a->decode(index);
                            s.current = index;
                        }
                        src = &s.bytes;
                        offset = p % chunk;
                    }
                    auto take = std::min<u64>(src->size() - offset, n - got);
                    memcpy(static_cast<char *>(dest) + got, src->data() + offset, take);
                    s.pos += take;
                    got += take;
                }
                return got;
            } catch (...) {
                return -1;
            }
        };
        write = [](Io *, const void *, u64) -> i64 { return -1; };
        seek = [](Io *obj, u64 p) {
            auto s = static_cast<Stream *>(obj);
            if (p > s->view->size)
                return 0;
            s->pos = p;
            return 1;
        };
        tell = [](Io *o) -> i64 { return static_cast<Stream *>(o)->pos; };
        length = [](Io *o) -> i64 { return static_cast<Stream *>(o)->view->size; };
        duplicate = [](Io *o) -> Io * {
            auto s = static_cast<Stream *>(o);
            auto x = new (std::nothrow) Stream(s->view);
            if (x)
                x->pos = s->pos;
            return x;
        };
        flush = [](Io *) { return 1; };
        destroy = [](Io *o) { delete static_cast<Stream *>(o); };
    }
};
// A save name can be reused. Hide only the immutable archive IDs visible
// under that name in this session, never a future save with the same name.
[[maybe_unused]] Entry local_entry(const Catalog &entries, std::string_view path) {
    if (!path.starts_with("save games/") && !path.starts_with("save games\\"))
        return {};
    path.remove_prefix(11);
    if (path.empty() || path.find_first_of("/\\") != path.npos)
        return {};
    for (auto &[_, a] : entries)
        // Destructive operations must never target a case-only sibling.
        if (!a->hidden && path == a->h.name)
            return a;
    return {};
}
std::string mount_name(const Entry &a) { return "shelf-" + utf8(a->path.stem()) + ".zip"; }

// The next successful worker scans the directory again. Only the worker
// may retire originals, even when Proton cannot create a child on restart.
class WorkerLaunch {
    static constexpr std::array<int, 3> delays{1, 4, 12};
    std::array<DWORD, delays.size() + 1> errors{};
    size_t failures = 0;
    int next = 0;
    bool finished = false;

  public:
    bool done() const { return finished; }
    void defer(const fs::path &dir) {
        if (finished)
            return;
        finished = true;
        log(dir, "Worker deferred. Pending work will be rechecked on the next clean exit "
                 "with a working helper.");
    }
    template <class Start> void tick(int elapsed, const fs::path &dir, Start start) {
        if (finished || elapsed < next)
            return;
        DWORD error = start();
        if (error == ERROR_SUCCESS) {
            finished = true;
            if (failures)
                log(dir, "Worker started after retry");
            return;
        }
        if (std::find(errors.begin(), errors.end(), error) == errors.end())
            log(dir, "CreateProcessW failed for hoi4_shelf_worker.exe, Win32 " + std::to_string(error));
        errors[failures] = error;
        // 731 and 1359 were observed during overlapping Proton sessions.
        bool retryable = error == ERROR_WAIT_1 || error == ERROR_INTERNAL_ERROR ||
                         error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
        if (!retryable || failures == delays.size()) {
            defer(dir);
            return;
        }
        next = elapsed + delays[failures++];
    }
};

#ifndef SHELF_TEST
struct Session {
    Catalog entries;
    std::map<std::string, Archive::Signature, NameLess> stale;
    std::unique_ptr<FileLock> game, guard;
    fs::path dir;
    std::mutex mutex;
    std::map<std::string, std::string> shown;
    std::vector<MemorySave> originals;
    std::map<std::string, u64> captured;
    void *(*open_write)(const char *) = nullptr;
    void *(*open_append)(const char *) = nullptr;
    long long (*write_bytes)(void *, const void *, u64) = nullptr;
    int (*close_file)(void *) = nullptr;
    int (*seek_file)(void *, u64) = nullptr;
    SaveCapture stream;
    std::atomic<bool> observing{};
    fs::path saves;
    int (*unmount)(const char *) = nullptr;
    int (*remove)(const char *) = nullptr;
};
Session session;
// Preserve a pre-existing slot before the game starts replacing it. Never
// report success to the game for a failed write.
void *open_save(const char *path) noexcept {
    try {
        std::string_view n(path ? path : "");
        if ((n.starts_with("save games/") || n.starts_with("save games\\")) &&
            n.ends_with("_temp.hoi4")) {
            n.remove_prefix(11);
            auto name = std::string(n.substr(0, n.size() - 10)) + ".hoi4";
            if (safe_name(name)) {
                auto p = session.dir.parent_path() /
                         fs::path(reinterpret_cast<const char8_t *>(name.c_str()));
                WIN32_FILE_ATTRIBUTE_DATA info{};
                if (GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &info)) {
                    bool need;
                    {
                        std::lock_guard guard(session.mutex);
                        size_t queued = info.nFileSizeLow;
                        for (const auto &item : session.originals)
                            queued += item.raw.size();
                        need = !info.nFileSizeHigh && queued <= 512 * chunk &&
                               session.captured[name] != ticks(info.ftLastWriteTime);
                    }
                    if (need) {
                        auto old = read_save(p);
                        std::lock_guard guard(session.mutex);
                        size_t queued = old.raw.size();
                        for (auto &item : session.originals)
                            queued += item.raw.size();
                        check(queued <= 512 * chunk, "history queue full");
                        session.originals.push_back(std::move(old));
                    }
                }
            }
        }
    } catch (...) {
        try {
            log(session.dir, "Could not capture previous slot");
        } catch (...) {
        }
    }
    auto f = session.open_write(path);
    if (session.observing)
        session.stream.opened(session.saves, path, f, false);
    return f;
}
void *append_save(const char *path) noexcept {
    auto f = session.open_append(path);
    if (session.observing)
        session.stream.opened(session.saves, path, f, true);
    return f;
}
long long write_save(void *file, const void *data, u64 count) noexcept {
    auto n = session.write_bytes(file, data, count);
    session.stream.wrote(file, data, count, n);
    return n;
}
int close_save(void *file) noexcept {
    auto result = session.close_file(file);
    session.stream.closed(file, result);
    return result;
}
int seek_save(void *file, u64 pos) noexcept {
    session.stream.cancel(file);
    return session.seek_file(file, pos);
}
int delete_save(const char *path) noexcept {
    // Preserve the game's own deletion and the accelerator's save-spool barrier.
    auto result = session.remove(path);
    if (!path)
        return result;
    try {
        std::lock_guard guard(session.mutex);
        Entry a;
        std::string_view requested(path);
        if (!requested.starts_with("save games/") && !requested.starts_with("save games\\"))
            return result;
        requested.remove_prefix(11);
        for (auto &[id, title] : session.shown)
            if (requested == title && !session.entries.at(id)->hidden) {
                a = session.entries.at(id);
                break;
            }
        if (!a)
            return result;
        auto physical =
            session.dir.parent_path() / fs::path(reinterpret_cast<const char8_t *>(requested.data()));
        if (fs::exists(physical))
            return result;
        // HOI4 also deletes the destination just before moving a completed
        // _temp.hoi4 over it. Leave the archive intact until the rename succeeds.
        auto temp = physical.parent_path() / (physical.stem().wstring() + L"_temp.hoi4");
        auto old = session.stale.find(a->h.name);
        if (fs::exists(temp) && (old == session.stale.end() || old->second != a->temporary_id(temp))) {
            a->stage(temp);
            log(session.dir, "Awaiting replacement " + std::string(a->h.name));
            return 1;
        }
        a->hide();
        auto name = mount_name(a);
        const bool detached = session.unmount(name.c_str());
        log(session.dir, (detached ? "Deleted " : "Pending unmount ") + std::string(a->h.name));
        return detached ? 1 : result;
    } catch (const std::exception &e) {
        try {
            log(session.dir, std::string("Could not record deletion: ") + e.what());
        } catch (...) {
        }
        return result;
    }
}
void enable_delete(HMODULE game, bool history, bool stream_capture) {
    session.unmount = (int (*)(const char *))GetProcAddress(game, "?PHYSFS_unmount@@YAHPEBD@Z");
    auto remove = GetProcAddress(game, "?PHYSFS_delete@@YAHPEBD@Z");
    check(session.unmount && remove, "unsupported PhysFS deletion");
    check(MH_Initialize() == MH_OK, "cannot initialize save deletion");
    check(MH_CreateHook(reinterpret_cast<void *>(remove), reinterpret_cast<void *>(delete_save),
                        reinterpret_cast<void **>(&session.remove)) == MH_OK &&
              MH_EnableHook(reinterpret_cast<void *>(remove)) == MH_OK,
          "cannot enable native save deletion");
    if (history) {
        auto open = GetProcAddress(game, "?PHYSFS_openWrite@@YAPEAUPHYSFS_File@@PEBD@Z");
        check(open &&
                  MH_CreateHook(reinterpret_cast<void *>(open), reinterpret_cast<void *>(open_save),
                                reinterpret_cast<void **>(&session.open_write)) == MH_OK &&
                  MH_EnableHook(reinterpret_cast<void *>(open)) == MH_OK,
              "cannot observe slot replacements");
        if (!stream_capture)
            return;
        auto observe = [&](const char *symbol, auto hook, auto original) {
            auto fn = reinterpret_cast<void *>(GetProcAddress(game, symbol));
            check(fn &&
                      MH_CreateHook(fn, reinterpret_cast<void *>(hook),
                                    reinterpret_cast<void **>(original)) == MH_OK &&
                      MH_EnableHook(fn) == MH_OK,
                  "Stream unavailable, using finalized files");
        };
        observe("?PHYSFS_openAppend@@YAPEAUPHYSFS_File@@PEBD@Z", append_save, &session.open_append);
        observe("?PHYSFS_seek@@YAHPEAUPHYSFS_File@@_K@Z", seek_save, &session.seek_file);
        observe("?PHYSFS_close@@YAHPEAUPHYSFS_File@@@Z", close_save, &session.close_file);
        observe("?PHYSFS_writeBytes@@YA_JPEAUPHYSFS_File@@PEBX_K@Z", write_save, &session.write_bytes);
        session.observing = true;
    }
}
[[maybe_unused]] DWORD worker(const fs::path &plugins) {
    auto exe = plugins / L"hoi4_shelf_worker.exe";
    auto command = L"\"" + exe.wstring() + L"\" " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, plugins.c_str(), &info,
                        &child)) {
        DWORD error = GetLastError();
        return error ? error : ERROR_GEN_FAILURE;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return ERROR_SUCCESS;
}
// Alive until the process exits, because the game keeps calling the hooks.
GameHost game_host;
AutoSaves *auto_saves = nullptr;
char post_order(void *campaign, void *command, char ai) noexcept {
    return auto_saves->post(campaign, command, ai);
}
void run_frame(char *idler) noexcept { auto_saves->frame(idler); }
char relate(char *status, char attack) noexcept { return auto_saves->relation(status, attack); }
void enable_saves(HMODULE game, const Settings &config) {
#ifdef SHELF_MOCK_HOST
    auto &at = *reinterpret_cast<const GameAddresses *>(GetProcAddress(game, "shelf_mock_addresses"));
#else
    auto &at = game_build(game).addresses;
#endif
    auto base = reinterpret_cast<char *>(game);
    auto &host = game_host;
    host.describe = reinterpret_cast<GameHost::Describe>(base + at.describe);
    host.forget = reinterpret_cast<GameHost::Forget>(base + at.forget);
    host.write = reinterpret_cast<GameHost::Write>(base + at.write);
    host.idler = reinterpret_cast<char *const *>(base + at.idler);
    host.state = reinterpret_cast<char *const *>(base + at.state);
    host.diplomacy = base + at.diplomacy;
    host.declare = base + at.declare;
    host.justify = base + at.justify;
    host.join = base + at.join;
    host.assign = base + at.assign;
    host.army = base + at.army;
    host.front = base + at.front;
    host.theater = base + at.theater;
    host.disband = base + at.disband;
    host.tick = base + at.tick;
    host.ping = base + at.ping;
    host.local = base + at.local;
    auto_saves = new AutoSaves(host, config, session.dir);
    auto prepare = [&](u32 offset, auto hook, auto original) {
        check(MH_CreateHook(base + offset, reinterpret_cast<void *>(hook),
                            reinterpret_cast<void **>(original)) == MH_OK &&
                  MH_QueueEnableHook(base + offset) == MH_OK,
              "cannot follow the game");
    };
    // Enable them together. A held order depends on the frame hook.
    prepare(at.frame, run_frame, &host.frame);
    if (config.save_triggers.any()) {
        prepare(at.relation, relate, &host.relation);
        prepare(at.post, post_order, &host.post);
    }
    check(MH_ApplyQueued() == MH_OK, "cannot follow the game");
    if (config.checkpoints)
        log(session.dir, "Checkpoints ready, every " + std::to_string(config.checkpoint_days) + " days");
    if (config.save_triggers.any())
        log(session.dir, "Event saves ready");
}
DWORD WINAPI start(void *module) {
    try {
        const auto plugins = module_dir(static_cast<HMODULE>(module));
        auto m = GetModuleHandleW(nullptr);
        auto init = (int (*)())GetProcAddress(m, "?PHYSFS_isInit@@YAHXZ");
        auto path = (const char *(*)())GetProcAddress(m, "?PHYSFS_getWriteDir@@YAPEBDXZ");
        auto point =
            (const char *(*)(const char *))GetProcAddress(m, "?PHYSFS_getMountPoint@@YAPEBDPEBD@Z");
        auto mount = (int (*)(Io *, const char *, const char *, int))GetProcAddress(
            m, "?PHYSFS_mountIo@@YAHPEAUPHYSFS_Io@@PEBD1H@Z");
        check(init && path && point && mount, "unsupported PhysFS exports");
        // The game rebuilds its search path during startup. Recheck the mount names
        // until startup settles, leaving the real save directory first in priority.
        for (int i = 0; i < 120 && (!init() || !path()); ++i)
            Sleep(500);
        check(init() && path(), "PhysFS did not initialize");
        auto root = fs::path(reinterpret_cast<const char8_t *>(path()));
        auto dir = shelf_dir(root);
#ifdef SHELF_MOCK_HOST
        check(fs::equivalent(root, fs::current_path()), "mock directory mismatch");
#else
        PWSTR doc = nullptr;
        check(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &doc)),
              "Documents unavailable");
        auto standard = fs::path(doc) / L"Paradox Interactive/Hearts of Iron IV";
        CoTaskMemFree(doc);
        check(fs::equivalent(root, standard), "custom user directory not supported");
#endif
        fs::create_directories(dir);
        session.game = std::make_unique<FileLock>(dir / L"game.lock", 100);
        session.guard = std::make_unique<FileLock>(dir / L"worker.lock", 1200);
        bool incomplete = false;
        session.dir = dir;
        session.saves = dir.parent_path();
        auto &entries = session.entries;
        entries = catalog(dir, &incomplete);
        // Do not expose an arbitrary winner for legacy case collisions.
        std::map<std::string, size_t, NameLess> counts;
        for (auto &[_, a] : entries)
            if (!a->hidden)
                ++counts[a->h.name];
        std::erase_if(entries, [&](const auto &item) {
            auto &a = item.second;
            if (a->hidden || counts.at(a->h.name) == 1)
                return false;
            incomplete = true;
            log(dir, "Ambiguous name, skipped " + item.first + " " + a->h.name);
            return true;
        });
        auto config = settings(plugins);
        if (config.checkpoints && !config.history)
            log(dir, "Checkpoints need history = true");
        if (config.save_triggers.any() && !config.history)
            log(dir, "save_triggers need history = true");
        bool tracking = config.history && !incomplete && !fs::exists(plugins / request_name);
        if (entries.empty() && !fs::exists(plugins / request_name) && !config.archive && !tracking) {
            log(dir, "Ready. Automatic archiving disabled.");
            return 0;
        }
        for (auto &[id, title] : titles(entries, config, session.saves)) {
            try {
                auto &a = entries.at(id);
                auto p = fs::path(reinterpret_cast<const char8_t *>(title.c_str()));
                auto temp = dir.parent_path() / (p.stem().wstring() + L"_temp.hoi4");
                if (fs::exists(temp))
                    session.stale.emplace(a->h.name, a->temporary_id(temp));
            } catch (const std::exception &e) {
                log(dir, e.what());
            }
        }
        auto install = [&] {
            std::lock_guard lock(session.mutex);
            if (!init() || !path())
                return false;
            bool complete = true;
            const auto names = titles(entries, config, session.saves);
            for (auto &[id, a] : entries) {
                auto zip = mount_name(a);
                if (a->hidden) {
                    if (session.unmount && point(zip.c_str()))
                        session.unmount(zip.c_str());
                    continue;
                }
                auto &title = names.at(id);
                if (point(zip.c_str())) {
                    if (session.shown[id] == title || !session.unmount)
                        continue;
                    if (!session.unmount(zip.c_str())) {
                        complete = false; // The game is reading it. Show the new label later.
                        continue;
                    }
                }
                // Another save can still be mounted under this title. Wait until it lets go.
                if (std::any_of(session.shown.begin(), session.shown.end(), [&](auto &other) {
                        return other.first != id && same_name(other.second, title) &&
                               entries.contains(other.first) &&
                               point(mount_name(entries.at(other.first)).c_str());
                    })) {
                    complete = false;
                    continue;
                }
                try {
                    auto io = std::make_unique<Stream>(std::make_shared<View>(a, title));
                    check(mount(io.get(), zip.c_str(), "save games", 1) != 0, "PhysFS mount failed");
                    io.release();
                    session.shown[id] = title;
                } catch (const std::exception &e) {
                    complete = false;
                    log(dir, "Retry " + id + " - " + e.what());
                }
            }
            return complete;
        };
        auto visible = std::count_if(entries.begin(), entries.end(),
                                     [](const auto &item) { return !item.second->hidden; });
        WorkerLaunch launch;
        bool announced = false;
        bool retry_mount = false;
        auto refresh = [&](int elapsed) {
            bool complete = install();
            retry_mount = !complete;
            if (complete && !incomplete && !announced) {
                log(dir, "Mounted " + std::to_string(visible) + " saves");
                announced = true;
            }
            if (launch.done() || ((!complete || incomplete) && !fs::exists(plugins / request_name)))
                return;
            try {
                launch.tick(elapsed, dir, [&]() -> DWORD {
#ifdef SHELF_MOCK_HOST
                    if (fs::exists(dir / "worker.fail"))
                        return ERROR_WAIT_1;
                    std::ofstream(dir / "worker.started") << "ok";
                    return ERROR_SUCCESS;
#else
                    return worker(plugins);
#endif
                });
            } catch (const std::exception &e) {
                log(dir, e.what());
                launch.defer(dir);
            }
        };
        refresh(0);
        FILETIME started{}, exit{}, kernel{}, user{};
        std::unique_ptr<History> history;
        if (tracking && GetProcessTimes(GetCurrentProcess(), &started, &exit, &kernel, &user))
            history = std::make_unique<History>(dir, config, catalog(dir));
        LaunchGate gate;
        unsigned launches = 0;
        for (unsigned elapsed = 1; history || (elapsed <= 120 && (visible || !launch.done()));
             ++elapsed) {
            Sleep(1000);
            // Chain after startup plugins (in particular the asynchronous save spool).
            if ((visible || history) && elapsed == 15) {
                try {
                    enable_delete(m, bool(history), config.stream_capture);
                    log(dir, "Deletion ready");
                } catch (const std::exception &e) {
                    log(dir, e.what());
                }
                try {
                    // The write hook keeps the version a new save replaces.
                    if (history && (config.checkpoints || config.save_triggers.any()) && session.open_write) {
                        enable_saves(m, config);
                        history->triggers = auto_saves;
                    }
                } catch (const std::exception &e) {
                    log(dir, std::string("Checkpoints and event saves unavailable: ") + e.what());
                }
            }
            bool changed = false;
            if (history) {
                try {
                    std::vector<MemorySave> old;
                    {
                        std::lock_guard lock(session.mutex);
                        old.swap(session.originals);
                    }
                    auto publish = [&](const Entry &a) {
                        if (!a)
                            return;
                        std::lock_guard lock(session.mutex);
                        session.entries.emplace(utf8(a->path.stem()), std::make_shared<Archive>(a->path))
                            .first->second->base = a->base;
                        changed = true;
                    };
                    for (auto &save : old) {
                        try {
                            publish(history->append(save, true));
                        } catch (const std::exception &e) {
                            log(dir, std::string("Previous slot skipped: ") + e.what());
                        }
                    }
                    history->events.read(root / "logs" / "game.log", config);
                    if (history->events.reset_timeline) {
                        history->previous.reset();
                        history->last_front = {};
                        history->events.reset_timeline = false;
                    }
                    if (history->triggers) {
                        gate.read(root / "logs" / "game.log", ticks(started));
                        // One read can cover leaving a campaign and starting another.
                        if (launches != gate.launches())
                            history->triggers->set_active(false);
                        launches = gate.launches();
                        history->triggers->set_active(gate.single_player());
                    }
                    history->scan(ticks(started), publish, false, &session.stream);
                    if (changed) {
                        std::lock_guard lock(session.mutex);
                        for (auto &[name, version] : history->recorded) {
                            auto it = entries.find(utf8(version->path.stem()));
                            if (it != entries.end())
                                it->second->tags = version->tags;
                        }
                        session.captured = history->captured;
                    }
                } catch (const std::exception &e) {
                    log(dir, e.what());
                }
            }
            if (elapsed <= 120 || changed || retry_mount)
                refresh(elapsed);
            if (elapsed == 120)
                launch.defer(dir);
        }
        launch.defer(dir);
    } catch (const std::exception &e) {
        try {
            log(module_dir(static_cast<HMODULE>(module)), e.what());
        } catch (...) {
        }
    }
    return 0;
}
#endif
} // namespace
#ifndef SHELF_TEST
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t exe[32768]{};
        if (GetModuleFileNameW(nullptr, exe, 32768)) {
            auto slash = wcsrchr(exe, L'\\');
            if (slash && !_wcsicmp(slash + 1, L"hoi4.exe")) {
                auto thread = CreateThread(nullptr, 0, start, module, 0, nullptr);
                if (thread)
                    CloseHandle(thread);
            }
        }
    }
    return TRUE;
}
#endif
