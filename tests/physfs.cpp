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
extern "C" __attribute__((noinline)) int remove_save(const char *) {
    InterlockedIncrement(&calls);
    return 0;
}
int main() try {
    auto dir = shelf_dir(".");
    check(fs::exists(dir / "fixture.ready"), "missing synthetic profile");
    std::ofstream("save games/Test save_temp.hoi4") << "abandoned";
    {
        FileLock held(dir / "worker.lock");
        check(LoadLibraryW(L".\\mock.dll") != nullptr, "plugin did not load");
        for (int i = 0; i < 100 && !fs::exists(dir / "game.lock"); ++i)
            Sleep(50);
        check(fs::exists(dir / "game.lock") && attempts == 0, "did not wait for worker");
    }
    for (int i = 0; i < 450; ++i) {
        std::ifstream log(dir / "shelf.log");
        std::string line;
        while (std::getline(log, line)) {
            if (line.find("Deletion ready") == line.npos)
                continue;
            check(attempts >= 3 && successes == 2, "mount retry or isolation failed");
            auto fn = reinterpret_cast<int (*)(const char *)>(
                GetProcAddress(GetModuleHandleW(nullptr), "?PHYSFS_delete@@YAHPEBD@Z"));
            check(fn && fn("save games/TEST SAVE.hoi4") && calls == 1, "delete hook failed");
            auto entries = catalog(dir);
            for (auto &[_, a] : entries)
                check(a->hidden == (std::string(a->h.name) == "Test save.hoi4"),
                      "wrong stale temp handling");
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
