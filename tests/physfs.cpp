// Only the test DLL accepts the current directory as its profile.
#include "game.hpp"
#include "shelf.hpp"
#include <atomic>
#include <iostream>
#include <set>
#include <thread>
using namespace shelf;

static std::set<std::string> mounted;
static std::atomic<int> attempts{}, successes{};
static volatile LONG calls = 0;
extern "C" {
GameAddresses shelf_mock_addresses;
}
// Enough of the game for one declaration of war.
alignas(8) static char mock_idler[0x700], mock_state[0x600];
static char *mock_idler_at = mock_idler, *mock_state_at = mock_state;
static char mock_diplomacy, mock_declare, mock_local, mock_app;
static char *mock_server = &mock_local;
alignas(8) static char mock_session[0x80];
static std::string mock_save;
static volatile LONG orders = 0, frames = 0, forgotten = 0;
using i64 = long long;
extern "C" void *open_write(const char *);
extern "C" long long write_bytes(void *, const void *, unsigned long long);
extern "C" int close_file(void *);
extern "C" __attribute__((noinline)) char post_order(void *, void *, char) {
    InterlockedIncrement(&orders);
    return 1;
}
extern "C" __attribute__((noinline)) void run_frame(char *) { InterlockedIncrement(&frames); }
// As the game does: a string with an inline buffer, then a temporary file and a rename.
extern "C" __attribute__((noinline)) void *describe_save(void *info) {
    const u64 capacity = 15;
    memcpy(static_cast<char *>(info) + 0x38, &capacity, sizeof capacity);
    return info;
}
extern "C" __attribute__((noinline)) void forget_save(void *) { InterlockedIncrement(&forgotten); }
extern "C" __attribute__((noinline)) char write_save(void *app, void *info, u64) {
    if (app != &mock_app)
        return 0;
    auto name = "save games/" + std::string(static_cast<char *>(info) + 0x20);
    auto temp = name.substr(0, name.size() - 5) + "_temp.hoi4";
    // Volatile pointers keep the compiler from bypassing the hooks.
    void *(*volatile open)(const char *) = open_write;
    auto file = open(temp.c_str());
    if (!file || write_bytes(file, mock_save.data(), mock_save.size()) != i64(mock_save.size()) ||
        !close_file(file))
        return 0;
    return MoveFileExA(temp.c_str(), name.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
extern "C" __attribute__((noinline)) char start_war(char *status, char) {
    *reinterpret_cast<void *volatile *>(status + 0x2e8) = status;
    return 1;
}
static void describe_mock() {
    auto rva = [](auto *p) {
        return u32(reinterpret_cast<char *>(p) - reinterpret_cast<char *>(GetModuleHandleW(nullptr)));
    };
    auto &at = shelf_mock_addresses;
    at.post = rva(post_order);
    at.frame = rva(run_frame);
    at.relation = rva(start_war);
    at.describe = rva(describe_save);
    at.forget = rva(forget_save);
    at.write = rva(write_save);
    at.idler = rva(&mock_idler_at);
    at.state = rva(&mock_state_at);
    at.diplomacy = rva(&mock_diplomacy);
    at.declare = rva(&mock_declare);
    at.local = rva(&mock_local);
    // The interface finds its session and the application through its virtual table.
    static void *(*methods[0x380 / 8])(void *);
    methods[0x88 / 8] = [](void *) { return static_cast<void *>(mock_session); };
    methods[0x378 / 8] = [](void *) { return static_cast<void *>(&mock_app); };
    auto table = &methods;
    memcpy(mock_idler, &table, sizeof table);
    auto server = &mock_server;
    memcpy(mock_session + 0x40, &server, sizeof server);
    mock_session[0x3c] = 1;
}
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
extern "C" __attribute__((noinline)) void *open_write(const char *name) {
    return CreateFileA(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}
extern "C" __attribute__((noinline)) void *open_append(const char *name) {
    auto h = CreateFileA(name, GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
        SetFilePointer(h, 0, nullptr, FILE_END);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
}
extern "C" __attribute__((noinline)) long long write_bytes(void *file, const void *buf,
                                                           unsigned long long len) {
    DWORD done = 0;
    return WriteFile(file, buf, DWORD(len), &done, nullptr) ? static_cast<long long>(done) : -1;
}
extern "C" __attribute__((noinline)) int close_file(void *file) { return CloseHandle(file) != 0; }
extern "C" __attribute__((noinline)) int seek_file(void *file, unsigned long long pos) {
    LARGE_INTEGER to;
    to.QuadPart = LONGLONG(pos);
    return SetFilePointerEx(file, to, nullptr, FILE_BEGIN) != 0;
}
template <class F> static F physfs(const char *name) {
    return reinterpret_cast<F>(GetProcAddress(GetModuleHandleW(nullptr), name));
}
static bool logged(const fs::path &dir, const std::string &needle) {
    std::ifstream log(dir / "shelf.log");
    std::string line;
    while (std::getline(log, line))
        if (line.find(needle) != line.npos)
            return true;
    return false;
}
static bool has_archive(const fs::path &dir, const std::string &content) {
    for (auto &[_, a] : catalog(dir)) {
        auto bytes = a->decode(0);
        if (std::string(bytes.begin(), bytes.end()) == content)
            return true;
    }
    return false;
}
// The plugin polls once a second.
template <class Condition> static void eventually(Condition done, const char *what) {
    for (int i = 0; i < 300; ++i) {
        if (done())
            return;
        Sleep(50);
    }
    throw std::runtime_error(what);
}
static void autosave_tests(const fs::path &dir) {
    check(logged(dir, "Checkpoints ready, every 2 days") && logged(dir, "Event saves ready"),
          "game hooks missing");
    auto fill = [](char mark) {
        mock_save = "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\nbranch=" + std::string(64, mark) +
                    "\r\nchecksum=\"" + std::string(32, '9') + "\"";
        return mock_save;
    };
    alignas(8) char command[0x60]{}, action[0x40]{};
    auto put = [](char *at, char *value) { memcpy(at, &value, sizeof value); };
    put(command, &mock_diplomacy);
    put(command + 0x28, action);
    put(action, &mock_declare);
    // Volatile pointers keep the compiler from bypassing the hooks.
    char (*volatile post)(void *, void *, char) = post_order;
    void (*volatile frame)(char *) = run_frame;
    auto hour = [&](int value) {
        memcpy(mock_state + 0x468, &value, sizeof value);
        frame(mock_idler);
    };
    auto launch = [](const char *mode) {
        std::ofstream("logs/game.log", std::ios::app) << "\t\t[[ Launching " << mode << "-game ]]\n";
    };
    const fs::path slot = "save games/shelf_auto.hoi4";
    fs::create_directory("logs");
    hour(0);
    hour(4800);
    check(!fs::exists(slot), "saved outside a campaign");
    launch("SINGLEPLAYER");
    eventually([&] { return logged(dir, "Campaign saves on"); }, "campaign saves stayed off");

    // Two checkpoints within one poll. The second replaces the first in the slot.
    hour(9600);
    check(!fs::exists(slot), "saved right after a launch");
    auto first = fill('1');
    hour(9648);
    check(fs::exists(slot) && forgotten == 1, "no checkpoint");
    Sleep(20); // Distinct file times.
    auto second = fill('2');
    hour(9696);
    eventually([&] { return has_archive(dir, first) && has_archive(dir, second); },
               "history lost a checkpoint");

    auto third = fill('3');
    post(mock_session, command, 0);
    check(orders == 0, "order not held");
    frame(mock_idler);
    check(orders == 1 && frames >= 6, "order not released");
    eventually(
        [&] {
            for (auto &[_, a] : catalog(dir))
                if (std::string_view(a->h.name).starts_with("SS-shelf_auto-") && a->tags.before == war)
                    return has_archive(dir, third);
            return false;
        },
        "event save has no label");
    size_t labelled = 0;
    for (auto &[_, a] : catalog(dir))
        labelled += std::string_view(a->h.name).starts_with("SS-shelf_auto-") && a->tags.before == war;
    check(labelled == 1, "label on a checkpoint");

    launch("MULTIPLAYER");
    eventually([&] { return logged(dir, "Campaign saves off"); }, "saves survived a multiplayer launch");
    fill('4');
    hour(20000);
    post(mock_session, command, 0);
    check(orders == 2 && forgotten == 3, "touched a multiplayer session");
    std::cout << "PASS checkpoints on schedule, held declaration, labels and multiplayer guard\n";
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
    std::ofstream("hoi4_shelf.toml") << "[shelf]\nhistory = true\nstream_capture = true\n"
                                           "checkpoints = true\ncheckpoint_days = 2\n"
                                           "save_triggers = [\"declare\"]\n";
    describe_mock();
    auto slot = fs::path("save games/manual.hoi4");
    auto sample =
        "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\nchecksum=\"" + std::string(32, 'a') + "\"";
    std::ofstream(slot, std::ios::binary) << sample;
    fs::last_write_time(slot, fs::file_time_type::clock::now() - std::chrono::hours(1));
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
            check(attempts >= 3 && successes == 2 && fs::exists(dir / "worker.started"),
                  "mount retry or isolation failed");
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
            auto open = reinterpret_cast<void *(*)(const char *)>(GetProcAddress(
                GetModuleHandleW(nullptr), "?PHYSFS_openWrite@@YAPEAUPHYSFS_File@@PEBD@Z"));
            auto close = physfs<int (*)(void *)>("?PHYSFS_close@@YAHPEAUPHYSFS_File@@@Z");
            check(open && close && close(open("save games/manual_temp.hoi4")),
                  "write hook broke caller");
            fs::remove(slot);
            for (int wait = 0; wait < 100 && successes < 3; ++wait)
                Sleep(50);
            bool found = false;
            for (auto &[_, a] : catalog(dir)) {
                if (!std::string_view(a->h.name).starts_with("SS-manual-"))
                    continue;
                auto bytes = a->decode(0);
                found = std::string(bytes.begin(), bytes.end()) == sample;
            }
            check(found && successes >= 3, "pre-existing manual slot lost");
            auto open_a =
                physfs<void *(*)(const char *)>("?PHYSFS_openAppend@@YAPEAUPHYSFS_File@@PEBD@Z");
            auto write = physfs<long long (*)(void *, const void *, unsigned long long)>(
                "?PHYSFS_writeBytes@@YA_JPEAUPHYSFS_File@@PEBX_K@Z");
            auto seek =
                physfs<int (*)(void *, unsigned long long)>("?PHYSFS_seek@@YAHPEAUPHYSFS_File@@_K@Z");
            check(open_a && write && seek && close, "stream mock exports missing");
            auto hex = std::string(32, 'b');
            auto head = "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\nchecksum=";
            auto whole = head + "\"" + hex + "\"";
            auto streamed = fs::path("save games/Stream_temp.hoi4");
            auto stream_final = fs::path("save games/Stream.hoi4");
            auto body = open("save games/Stream_temp.hoi4");
            check(body && write(body, head.data(), head.size()) == static_cast<long long>(head.size()) &&
                      close(body),
                  "stream body write failed");
            bool appended = false;
            std::thread([&] {
                auto f = open_a("save games/Stream_temp.hoi4");
                const std::string parts[] = {"\"", hex, "\""};
                bool ok = f != nullptr;
                for (auto &part : parts)
                    ok = ok && write(f, part.data(), part.size()) == static_cast<long long>(part.size());
                appended = f && close(f) && ok;
            }).join();
            check(appended, "stream append failed");
            auto sentinel = "HOI4txt\r\ngame_unique_id=\"" + guid() + "\"\r\nchecksum=\"" +
                            std::string(32, 'd') + "\"";
            std::ofstream("save games/Sentinel.hoi4", std::ios::binary) << sentinel;
            bool scanned = false;
            for (int wait = 0; wait < 200 && !(scanned = has_archive(dir, sentinel)); ++wait)
                Sleep(50);
            check(scanned, "sentinel save was never archived");
            check(!has_archive(dir, whole), "history before rename");
            fs::rename(streamed, stream_final);
            bool hit = false;
            for (int wait = 0;
                 wait < 100 && !(hit = has_archive(dir, whole) && logged(dir, "Stream hit Stream.hoi4"));
                 ++wait)
                Sleep(50);
            check(hit, "stream hit archive or log missing");
            auto rtemp = fs::path("save games/Replaced_temp.hoi4");
            auto common = "\r\nfiller=" + std::string(40, 'z') + "\r\nchecksum=";
            auto lead = [](const std::string &id, char fill) {
                return "HOI4txt\r\ngame_unique_id=\"" + id + "\"\r\nmiddle=" + std::string(64, fill);
            };
            auto old_head = lead(guid(), 'o') + common;
            auto new_head = lead(guid(), 'n') + common;
            auto rtail = "\"" + std::string(32, 'e') + "\"";
            check(old_head.size() == new_head.size() && old_head != new_head &&
                      (common + rtail).size() >= 64,
                  "replaced fixture is malformed");
            auto first = open("save games/Replaced_temp.hoi4");
            check(first &&
                      write(first, old_head.data(), old_head.size()) ==
                          static_cast<long long>(old_head.size()) &&
                      close(first),
                  "replaced old body write failed");
            fs::rename(rtemp, "save games/Replaced_old.keep");
            {
                std::ofstream second(rtemp, std::ios::binary);
                second << new_head;
                check(second.good(), "replaced new body write failed");
            }
            auto again = open_a("save games/Replaced_temp.hoi4");
            check(again &&
                      write(again, rtail.data(), rtail.size()) == static_cast<long long>(rtail.size()) &&
                      close(again),
                  "replaced append failed");
            fs::rename(rtemp, "save games/Replaced.hoi4");
            auto replaced = new_head + rtail;
            bool new_only = false;
            for (int wait = 0; wait < 100 && !(new_only = has_archive(dir, replaced)); ++wait)
                Sleep(50);
            check(new_only && !has_archive(dir, old_head + rtail) &&
                      !logged(dir, "Stream hit Replaced.hoi4"),
                  "replaced temp reused stale stream state");
            auto fallback = fs::path("save games/Seek_temp.hoi4");
            auto fh = open("save games/Seek_temp.hoi4");
            check(fh && write(fh, head.data(), head.size()) == static_cast<long long>(head.size()) &&
                      close(fh),
                  "seek body write failed");
            auto ap = open_a("save games/Seek_temp.hoi4");
            auto tail = "\"" + std::string(32, 'c') + "\"";
            auto normal = head + tail;
            check(ap && seek(ap, head.size()) &&
                      write(ap, tail.data(), tail.size()) == static_cast<long long>(tail.size()) &&
                      close(ap),
                  "seek write failed");
            fs::rename(fallback, "save games/Seek.hoi4");
            bool fell_back = false;
            for (int wait = 0; wait < 100 && !(fell_back = has_archive(dir, normal)); ++wait)
                Sleep(50);
            check(fell_back && !logged(dir, "Stream hit Seek.hoi4"), "seek did not use file fallback");
            auto inplace_head = lead(guid(), 'p') + common;
            auto edited_head = inplace_head;
            auto edit_at = inplace_head.find("middle=") + 7 + 10;
            edited_head.replace(edit_at, 4, "QQQQ");
            auto inplace_tail = "\"" + std::string(32, 'f') + "\"";
            check(inplace_head.size() == edited_head.size() && inplace_head != edited_head &&
                      inplace_head.size() - (edit_at + 4) + inplace_tail.size() >= 64,
                  "in-place fixture is malformed");
            auto inplace_temp = fs::path("save games/Inplace_temp.hoi4");
            auto ih = open("save games/Inplace_temp.hoi4");
            check(ih &&
                      write(ih, inplace_head.data(), inplace_head.size()) ==
                          static_cast<long long>(inplace_head.size()) &&
                      close(ih),
                  "in-place body write failed");
            auto native = open_a("save games/Inplace_temp.hoi4");
            LARGE_INTEGER to;
            DWORD wrote = 0;
            to.QuadPart = static_cast<LONGLONG>(edit_at);
            bool patched = native && SetFilePointerEx(native, to, nullptr, FILE_BEGIN) &&
                           WriteFile(native, "QQQQ", 4, &wrote, nullptr) && wrote == 4;
            to.QuadPart = static_cast<LONGLONG>(inplace_head.size());
            patched = patched && SetFilePointerEx(native, to, nullptr, FILE_BEGIN);
            check(patched &&
                      write(native, inplace_tail.data(), inplace_tail.size()) ==
                          static_cast<long long>(inplace_tail.size()) &&
                      close(native),
                  "in-place native patch failed");
            fs::rename(inplace_temp, "save games/Inplace.hoi4");
            bool patched_in = false;
            auto inplace_full = edited_head + inplace_tail;
            for (int wait = 0; wait < 100 && !(patched_in = has_archive(dir, inplace_full)); ++wait)
                Sleep(50);
            check(patched_in && !has_archive(dir, inplace_head + inplace_tail) &&
                      !logged(dir, "Stream hit Inplace.hoi4"),
                  "native in-place edit reused stale stream bytes");
            autosave_tests(dir);
            std::cout
                << "PASS startup lock, mount retry, hooked deletion, stale temp, pre-write capture\n";
            return 0;
        }
        Sleep(50);
    }
    throw std::runtime_error("deletion hook not installed");
} catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
}
