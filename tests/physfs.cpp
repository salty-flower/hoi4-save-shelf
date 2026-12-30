// Only the test DLL accepts the current directory as its profile.
#include "shelf.hpp"
#include <atomic>
#include <iostream>
#include <set>
using namespace shelf;

static std::set<std::string> mounted;
static std::atomic<int> attempts{}, successes{};
static volatile LONG calls = 0;
extern "C" int initialized() { return 1; }
extern "C" const char *write_dir() { return "."; }
extern "C" const char *point(const char *name) {
    return mounted.contains(name) ? "save games" : nullptr;
}
extern "C" int mount_io(void *, const char *name, const char *, int) {
    if (++attempts == 1)
        return 0;
    mounted.insert(name);
    ++successes;
    return 1;
}
extern "C" int unmount_io(const char *name) { return int(mounted.erase(name)); }
extern "C" __attribute__((noinline)) int remove_save(const char *name) {
    InterlockedIncrement(&calls);
    return DeleteFileA(name) != 0;
}
int main(int argc, char **argv) try {
    auto dir = shelf_dir(".");
    if (argc == 2 && std::string_view(argv[1]) == "--empty-retry") {
        check(fs::create_directories(dir), "expected a fresh profile");
        std::ofstream("hoi4_shelf.ini") << "[shelf]\narchive=1\n";
        std::ofstream(dir / "worker.fail") << "simulate 731";
        check(LoadLibraryW(L".\\mock.dll") != nullptr, "plugin did not load");
        for (int i = 0; i < 200; ++i) {
            std::ifstream log(dir / "shelf.log");
            std::string line;
            while (std::getline(log, line)) {
                if (line.find("Win32 731") != line.npos)
                    fs::remove(dir / "worker.fail");
                if (line.starts_with("Worker started after retry")) {
                    check(attempts == 0 && fs::exists(dir / "worker.started"), "empty profile retry");
                    std::cout << "PASS worker retry with no archives\n";
                    return 0;
                }
            }
            Sleep(50);
        }
        throw std::runtime_error("missing empty profile retry");
    }
    check(fs::exists(dir / "fixture.ready"), "missing synthetic profile");
    std::ofstream("save games/Test save_temp.hoi4") << "abandoned";
    {
        FileLock held(dir / "worker.lock");
        check(LoadLibraryW(L".\\mock.dll") != nullptr, "plugin did not load");
        for (int i = 0; i < 100 && !fs::exists(dir / "game.lock"); ++i)
            Sleep(50);
        Sleep(500);
        check(fs::exists(dir / "game.lock") && attempts == 0, "did not wait for worker");
    }
    for (int i = 0; i < 100 && successes == 0; ++i)
        Sleep(20);
    check(successes == 1 && !fs::exists(dir / "worker.started"), "worker before successful retry");
    for (int i = 0; i < 450; ++i) {
        std::ifstream log(dir / "shelf.log");
        std::string line;
        while (std::getline(log, line)) {
            if (line.find("Deletion ready") == line.npos)
                continue;
            check(attempts >= 3 && successes == 2 && fs::exists(dir / "worker.started"), "mount retry or isolation failed");
            auto fn = reinterpret_cast<int (*)(const char *)>(
                GetProcAddress(GetModuleHandleW(nullptr), "?PHYSFS_delete@@YAHPEBD@Z"));
            const char *raw = "save games/second.hoi4";
            const char *temp = "save games/second_temp.hoi4";
            for (bool overwrite : {false, true}) {
                std::ofstream(raw) << "HOI4txt newer";
                if (overwrite)
                    std::ofstream(temp) << "HOI4txt replacement";
                check(fn && fn(raw) && !fs::exists(raw), "raw delete failed");
                if (overwrite)
                    fs::rename(temp, raw);
                for (auto &[_, a] : catalog(dir))
                    check(!a->hidden && !fs::exists(a->pending()), "case sibling touched");
            }
            check(fn("save games/Test save.hoi4") && calls == 3, "delete hook failed");
            auto entries = catalog(dir);
            for (auto &[_, a] : entries)
                check(a->hidden == (std::string(a->h.name) == "Test save.hoi4"),
                      "wrong stale temp handling");
            std::ofstream(temp) << "HOI4txt updated";
            check(fn("save games/Second.hoi4"), "genuine overwrite failed");
            for (auto &[_, a] : catalog(dir))
                if (std::string(a->h.name) == "Second.hoi4")
                    check(!a->hidden && fs::exists(a->pending()), "missing overwrite marker");
            std::cout << "PASS startup lock, mount retry, hooked deletion, stale temp\n";
            return 0;
        }
        Sleep(50);
    }
    throw std::runtime_error("deletion hook not installed");
} catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
}
