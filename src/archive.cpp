#include "shelf.hpp"
#include "history.hpp"
#include <objbase.h>
#include <set>
#include <shlobj.h>
#include <shellapi.h>
using namespace shelf;

namespace {
struct Source {
    Handle file;
    Header h;
    SaveFormat format;
    explicit Source(const fs::path &p)
        : file(CreateFileW(p.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {
        BY_HANDLE_FILE_INFORMATION info;
        check(GetFileInformationByHandle(file.h, &info) &&
                  !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                  info.nNumberOfLinks == 1,
              "not a regular save");
        h.size = (u64(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        check(h.size >= 8 && h.size <= limit, "save outside supported size range");
        h.time = info.ftLastWriteTime;
        auto name = utf8(p.filename());
        check(safe_name(name), "unsafe save name");
        strcpy(h.name, name.c_str());
        auto header = read(0, 8192);
        format = save_format(header);
        check(format != SaveFormat::unknown, "unknown save format");
        strcpy(h.game, campaign(header).c_str());
    }
    Bytes read(size_t i, size_t max = chunk) {
        LARGE_INTEGER pos{};
        pos.QuadPart = i * chunk;
        Bytes buf(std::min<u64>(max, h.size - i * chunk));
        DWORD got = 0;
        check(SetFilePointerEx(file.h, pos, nullptr, FILE_BEGIN) &&
                  ReadFile(file.h, buf.data(), DWORD(buf.size()), &got, nullptr) && got == buf.size(),
              "save read failed");
        return buf;
    }
    void retire() {
        FILE_DISPOSITION_INFO disposition{TRUE};
        check(SetFileInformationByHandle(file.h, FileDispositionInfo, &disposition, sizeof disposition),
              "cannot retire verified original");
    }
};
void encode(Source &src, const Entry &base, const fs::path &target) {
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    encode_stream(src, base, out);
    out.close();
    check(bool(out), "archive close failed");
}
bool same(Source &src, const Entry &a) {
    if (src.h.size != a->h.size || CompareFileTime(&src.h.time, &a->h.time))
        return false;
    for (size_t i = 0; i < a->parts.size(); ++i)
        if (src.read(i) != a->decode(i))
            return false;
    return true;
}
u64 available(const fs::path &dir) { return fs::space(dir).available; }
using SpaceProbe = u64 (*)(const fs::path &);
void restore(const Entry &a, const fs::path &saves, SpaceProbe space = available) {
    auto dest = saves / fs::path(reinterpret_cast<const char8_t *>(a->h.name));
    if (fs::exists(dest))
        return;
    check(space(saves) >= a->h.size + 64 * chunk, "not enough space to restore");
    Temp tmp{a->path.parent_path() / (guid() + ".partial")};
    std::ofstream out(tmp.path, std::ios::binary);
    u32 sum = 0;
    for (size_t i = 0; i < a->parts.size(); ++i) {
        auto b = a->decode(i);
        sum = crc(b.data(), b.size(), sum);
        write_exact(out, b.data(), b.size());
    }
    out.close();
    check(out && sum == a->h.checksum, "restore failed");
    tmp.commit(dest, &a->h.time);
}
// Slot count can be overridden at launch. Protect existing rotation files
// even when many more recent manual saves would push them out of the window.
void compact(const fs::path &saves, const fs::path &dir, Catalog &c, size_t retain,
             SpaceProbe space = available) {
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (auto &e : fs::directory_iterator(saves)) {
        if (e.path().extension() == ".hoi4" && !e.path().filename().wstring().ends_with(L"_temp.hoi4") &&
            !autosave(e.path().stem().wstring()) && fs::is_regular_file(e.symlink_status()))
            files.emplace_back(e.last_write_time(), e.path());
    }
    if (files.size() <= retain)
        return;
    std::sort(files.begin(), files.end());
    files.resize(files.size() - retain);
    std::map<std::string, Entry, NameLess> names;
    for (auto &[id, a] : c) {
        if (!a->hidden && !names.emplace(a->h.name, a).second) {
            log(dir, "Conflicting archive names, kept originals");
            return;
        }
    }
    SnapshotPolicy policy(c);
    for (auto &[stamp, p] : files) {
        // A restarting game holds this lock while waiting for worker.lock.
        try {
            FileLock probe(dir / L"game.lock");
        } catch (const std::exception &) {
            log(dir, "Game starting or lock unavailable, stopped compression");
            return;
        }
        try {
            Source source(p);
            if (fs::last_write_time(p) != stamp) {
                log(dir, "Changed since scan, kept " + utf8(p.filename()));
                continue;
            }
            if (auto it = names.find(source.h.name); it != names.end()) {
                // An interrupted commit can leave both copies. Never discard a replacement.
                if (std::string_view(source.h.name) == it->second->h.name && same(source, it->second))
                    source.retire();
                else
                    log(dir, "Name in use, kept original: " + utf8(p.filename()));
                continue;
            }
            auto [ref, ordinal] = policy.plan(source.h.game, source.format);
            source.h.ordinal = ordinal;
            if (space(dir) < 64 * chunk + source.h.size * (ref ? 2 : 1) + chunk) {
                log(dir, "Low space, kept originals");
                break;
            }
            auto id = guid();
            Temp full{dir / (id + ".full.tmp")}, delta{dir / (id + ".delta.tmp")};
            encode(source, nullptr, full.path);
            if (ref)
                encode(source, ref, delta.path);
            bool use = ref && worthwhile_delta(fs::file_size(full.path), fs::file_size(delta.path));
            Temp &chosen = use ? delta : full;
            if (fs::file_size(chosen.path) >= source.h.size)
                continue;
            auto target = dir / (id + ".h4s");
            chosen.commit(target);
            auto saved = std::make_shared<Archive>(target);
            if (use)
                saved->base = ref;
            check(same(source, saved), "round trip mismatch");
            policy.accept(saved, source.format);
            names.emplace(source.h.name, saved);
            c.emplace(id, saved);
            source.retire();
            log(dir, std::string(use ? "Delta " : "Full ") + utf8(p.filename()));
        } catch (const std::exception &e) {
            log(dir, "Kept " + utf8(p.filename()) + " - " + e.what());
        }
    }
}
// Reclaim dependants first. A failed unlink must leave its dictionary pinned.
void collect(Catalog &entries) {
    std::set<std::string> pinned;
    auto unlink = [](const Entry &e) {
        if (!DeleteFileW(e->path.c_str()))
            return false;
        DeleteFileW(e->marker().c_str());
        DeleteFileW(e->tag_path().c_str());
        return true;
    };
    std::erase_if(entries, [&](const auto &pair) {
        auto &a = pair.second;
        if (!a->base)
            return false;
        if (a->hidden && unlink(a))
            return true;
        pinned.insert(a->h.base);
        return false;
    });
    std::erase_if(entries, [&](const auto &pair) {
        auto &a = pair.second;
        return !a->base && a->hidden && !pinned.contains(pair.first) && unlink(a);
    });
}
void preserve_version(const Entry &a, Catalog &entries) {
    MemorySave old;
    old.raw.reserve(a->h.size);
    for (size_t i = 0; i < a->parts.size(); ++i) {
        auto block = a->decode(i);
        old.raw.insert(old.raw.end(), block.begin(), block.end());
    }
    check(crc(old.raw.data(), old.raw.size()) == a->h.checksum, "damaged original");
    old.init(fs::path(reinterpret_cast<const char8_t *>(a->h.name)), a->h.time);
    for (auto &[_, version] : entries) {
        if (version->hidden || strcmp(version->h.name, old.h.name))
            continue;
        check(version->h.size == old.raw.size(), "history name conflict");
        for (size_t i = 0; i < version->parts.size(); ++i) {
            auto block = version->decode(i);
            auto raw = old.read(i);
            check(std::equal(block.begin(), block.end(), raw.begin(), raw.end()), "history mismatch");
        }
        return;
    }
    SnapshotPolicy policy(entries);
    auto saved = publish_version(old, a->path.parent_path(), policy);
    entries.emplace(utf8(saved->path.stem()), saved);
}
void replaced(const fs::path &saves, Catalog &entries, bool history) {
    for (auto &[id, a] : entries) {
        if (a->hidden || !fs::exists(a->pending()))
            continue;
        auto title = display_name(a);
        auto p = saves / fs::path(reinterpret_cast<const char8_t *>(title.c_str()));
        if (!fs::exists(p) || fs::exists(saves / (p.stem().wstring() + L"_temp.hoi4"))) {
            DeleteFileW(a->pending().c_str());
            continue;
        }
        try {
            Archive::Signature expected;
            {
                std::ifstream pending(a->pending(), std::ios::binary);
                read_exact(pending, expected.data(), sizeof expected);
                check(pending.peek() == EOF, "invalid replacement marker");
            }
            Source replacement(p);
            if (a->identity(replacement.file.h) == expected) {
                if (history)
                    preserve_version(a, entries);
                a->hide();
                log(a->path.parent_path(), "Replaced " + std::string(a->h.name));
            } else
                DeleteFileW(a->pending().c_str());
        } catch (const std::exception &e) {
            log(a->path.parent_path(), "Kept archive " + std::string(a->h.name) + " - " + e.what());
        }
    }
}
void cleanup(const fs::path &dir) {
    for (auto &file : fs::directory_iterator(dir)) {
        auto name = utf8(file.path().filename());
        if (name.size() <= 36 || !valid_id(name.substr(0, 36)) ||
            !fs::is_regular_file(file.symlink_status()))
            continue;
        auto suffix = name.substr(36);
        bool ours = suffix == ".full.tmp" || suffix == ".delta.tmp" || suffix == ".partial";
        for (std::string prefix : {".deleted.", ".replacing.", ".labels."}) {
            if (!suffix.starts_with(prefix) || !suffix.ends_with(".tmp"))
                continue;
            if (suffix.size() <= prefix.size() + 4)
                continue;
            auto token = suffix.substr(prefix.size(), suffix.size() - prefix.size() - 4);
            ours = valid_id(token) || (!token.empty() && token.size() <= 10 &&
                                       token.find_first_not_of("0123456789") == token.npos);
        }
        if (ours && !DeleteFileW(file.path().c_str()))
            log(dir, "Cannot clear temporary file " + name);
    }
}
void recover(const Catalog &entries, const fs::path &saves, const std::string &name, bool incomplete) {
    auto dir = saves / L"Save Shelf";
    bool found = false;
    std::map<std::string, size_t, NameLess> counts;
    size_t exact = 0;
    for (auto &[_, a] : entries) {
        if (a->hidden)
            continue;
        ++counts[a->h.name];
        if (name == a->h.name)
            ++exact;
    }
    for (auto &[_, a] : entries) {
        if (a->hidden || (name != "*" && (exact ? name != a->h.name : !same_name(name, a->h.name))))
            continue;
        found = true;
        try {
            check(exact == 1 || counts.at(a->h.name) == 1, "ambiguous archive name");
            auto dest = saves / fs::path(reinterpret_cast<const char8_t *>(a->h.name));
            if (fs::exists(dest)) {
                Source existing(dest);
                check(same(existing, a), "different file already exists");
                log(dir, "Verified existing " + std::string(a->h.name));
                continue;
            }
            restore(a, saves);
            log(dir, "Restored " + std::string(a->h.name));
        } catch (const std::exception &e) {
            incomplete = true;
            log(dir, "Could not restore " + std::string(a->h.name) + " - " + e.what());
        }
    }
    check(found, "restore request did not match a save");
    check(!incomplete, "Restore incomplete. Check shelf.log.");
    log(dir, "Restore finished. Verify saves and remove any restore request.");
}
void offline(const fs::path &saves, const std::string &name) {
    check(saves.is_absolute() && (name == "*" || safe_name(name)), "invalid recovery arguments");
    auto dir = saves / L"Save Shelf";
    FileLock lock(dir / L"worker.lock");
    cleanup(dir);
    bool incomplete = false;
    auto entries = catalog(dir, &incomplete);
    recover(entries, saves, name, incomplete);
}
void run(const fs::path &root, const fs::path &plugins, u64 since = 0) {
    auto dir = shelf_dir(root), saves = root / L"save games";
    if (!fs::is_directory(saves))
        return;
    fs::create_directories(dir);
    FileLock lock(dir / L"worker.lock");
    cleanup(dir);
    const auto request = plugins / request_name;
    bool incomplete = false;
    auto entries = catalog(dir, &incomplete);
    auto config = settings(plugins);
    if (!incomplete)
        replaced(saves, entries, config.history);
    if (fs::exists(request)) {
        if (!incomplete)
            collect(entries);
        std::ifstream in(request);
        std::string name;
        std::getline(in, name);
        if (name.starts_with("\xef\xbb\xbf"))
            name.erase(0, 3);
        recover(entries, saves, name, incomplete);
        return;
    }
    if (!incomplete) {
        if (config.history && since) {
            History history(dir, config, entries);
            history.scan(since, [&](const Entry &a) { entries.emplace(utf8(a->path.stem()), a); }, true);
        }
        // Keep deletion markers through the scan of still-live slots.
        collect(entries);
        if (config.archive)
            compact(saves, dir, entries, config.keep_manual);
    }
}
} // namespace
#ifndef SHELF_TEST
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arg, int) {
    auto plugins = module_dir(nullptr);
    try {
        if (std::wstring_view(arg).starts_with(L"--restore")) {
            int count = 0;
            auto args = CommandLineToArgvW(GetCommandLineW(), &count);
            std::unique_ptr<void, decltype(&LocalFree)> owner(args, LocalFree);
            check(args && count == 4 && std::wstring_view(args[1]) == L"--restore",
                  "usage: --restore <absolute save games directory> <filename or *>");
            offline(args[2], utf8(args[3]));
            return 0;
        }
        wchar_t *end = nullptr;
        DWORD pid = wcstoul(arg, &end, 10);
        check(pid && end && !*end, "worker requires a running HOI4 session");
        Handle game(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        wchar_t image[32768];
        DWORD length = 32768;
        check(QueryFullProcessImageNameW(game.h, 0, image, &length) &&
                  fs::equivalent(image, plugins.parent_path() / L"hoi4.exe"),
              "wrong game process");
        PWSTR doc = nullptr;
        check(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &doc)),
              "Documents unavailable");
        auto root = fs::path(doc) / L"Paradox Interactive/Hearts of Iron IV";
        CoTaskMemFree(doc);
        FILETIME started{}, exit{}, kernel{}, user{};
        auto since = GetProcessTimes(game.h, &started, &exit, &kernel, &user) ? ticks(started) : 0;
        check(WaitForSingleObject(game.h, INFINITE) == WAIT_OBJECT_0, "game wait failed");
        DWORD code;
        check(GetExitCodeProcess(game.h, &code) && code == 0, "unclean exit, skipping");
        run(root, plugins, since);
        return 0;
    } catch (const std::exception &e) {
        log(plugins, e.what());
        return 1;
    }
}
#endif
