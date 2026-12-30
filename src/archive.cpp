#include "shelf.hpp"
#include <objbase.h>
#include <set>
#include <shlobj.h>
#include <shellapi.h>
using namespace shelf;

namespace {
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE v) : h(v) {
        check(h && h != INVALID_HANDLE_VALUE, "file or process unavailable");
    }
    ~Handle() { CloseHandle(h); }
    Handle(const Handle &) = delete;
};
struct Temp {
    fs::path path;
    ~Temp() {
        if (!path.empty())
            DeleteFileW(path.c_str());
    }
    void commit(const fs::path &dest, FILETIME *stamp = nullptr) {
        Handle f(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, 0, nullptr));
        if (stamp)
            check(SetFileTime(f.h, nullptr, nullptr, stamp), "cannot restore timestamp");
        check(FlushFileBuffers(f.h), "flush failed");
        check(MoveFileExW(path.c_str(), dest.c_str(), MOVEFILE_WRITE_THROUGH),
              "commit failed or destination exists");
        path.clear();
    }
};
struct Source {
    Handle file;
    Header h;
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
        std::string_view magic(reinterpret_cast<char *>(header.data()), 7);
        check(magic == "HOI4txt" || magic == "HOI4bin", "unknown save format");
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
    auto h = src.h;
    if (base)
        strcpy(h.base, utf8(base->path.stem()).c_str());
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    std::vector<Part> parts((h.size + chunk - 1) / chunk);
    out.seekp(sizeof h + parts.size() * sizeof(Part));
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> ctx(ZSTD_createCCtx(), ZSTD_freeCCtx);
    check(bool(ctx), "no encoder");
    Bytes coded(ZSTD_compressBound(chunk));
    for (size_t i = 0; i < parts.size(); ++i) {
        auto bytes = src.read(i);
        Bytes dict;
        if (base && i < base->parts.size())
            dict = base->decode(i);
        auto n = ZSTD_compress_usingDict(ctx.get(), coded.data(), coded.size(), bytes.data(),
                                         bytes.size(), dict.data(), dict.size(), 6);
        check(!ZSTD_isError(n), "compression failure");
        write_exact(out, coded.data(), n);
        parts[i] = {u32(n), crc(bytes.data(), bytes.size())};
        h.checksum = crc(bytes.data(), bytes.size(), h.checksum);
    }
    h.metadata = seal(h, parts);
    out.seekp(0);
    write_exact(out, &h, sizeof h);
    write_exact(out, parts.data(), parts.size() * sizeof(Part));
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
bool autosave(std::wstring stem) {
    for (auto &ch : stem)
        if (ch >= L'A' && ch <= L'Z')
            ch += L'a' - L'A';
    if (stem == L"autosave" || stem == L"oldautosave" || stem == L"olderautosave")
        return true;
    constexpr std::wstring_view prefix = L"autosave_";
    return stem.starts_with(prefix) && stem.size() > prefix.size() &&
           stem.find_first_not_of(L"0123456789", prefix.size()) == stem.npos;
}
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
    struct Group {
        Entry snapshot;
        size_t count = 0;
    };
    std::map<std::string, Group> groups;
    std::map<std::string, Entry, NameLess> names;
    for (auto &[id, a] : c) {
        if (!a->hidden && !names.emplace(a->h.name, a).second) {
            log(dir, "Conflicting archive names, kept originals");
            return;
        }
        if (*a->h.game) {
            auto &g = groups[a->h.game];
            g.count = std::max<size_t>(g.count, a->h.ordinal + 1);
            if (!a->hidden && !*a->h.base && a->h.ordinal % group == 0 &&
                (!g.snapshot || a->h.ordinal > g.snapshot->h.ordinal))
                g.snapshot = a;
        }
    }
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
            auto &g = groups[source.h.game];
            source.h.ordinal = g.count;
            Entry ref = (*source.h.game && g.snapshot && g.count - g.snapshot->h.ordinal < group)
                            ? g.snapshot
                            : nullptr;
            if (!ref && g.count % group)
                source.h.ordinal = g.count = (g.count / group + 1) * group;
            if (space(dir) < 64 * chunk + source.h.size * (ref ? 2 : 1) + chunk) {
                log(dir, "Low space, kept originals");
                break;
            }
            auto id = guid();
            Temp full{dir / (id + ".full.tmp")}, delta{dir / (id + ".delta.tmp")};
            encode(source, nullptr, full.path);
            if (ref)
                encode(source, ref, delta.path);
            bool use = ref && fs::file_size(delta.path) < fs::file_size(full.path);
            Temp &chosen = use ? delta : full;
            if (fs::file_size(chosen.path) >= source.h.size)
                continue;
            auto target = dir / (id + ".h4s");
            chosen.commit(target);
            auto saved = std::make_shared<Archive>(target);
            if (use)
                saved->base = ref;
            check(same(source, saved), "round trip mismatch");
            if (!ref)
                g.snapshot = saved;
            ++g.count;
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
void replaced(const fs::path &saves, Catalog &entries) {
    for (auto &[id, a] : entries) {
        if (a->hidden || !fs::exists(a->pending()))
            continue;
        auto p = saves / fs::path(reinterpret_cast<const char8_t *>(a->h.name));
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
        for (std::string prefix : {".deleted.", ".replacing."}) {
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
void run(const fs::path &root, const fs::path &plugins) {
    auto dir = shelf_dir(root), saves = root / L"save games";
    if (!fs::is_directory(saves))
        return;
    fs::create_directories(dir);
    FileLock lock(dir / L"worker.lock");
    cleanup(dir);
    const auto request = plugins / request_name;
    bool incomplete = false;
    auto entries = catalog(dir, &incomplete);
    if (!incomplete) {
        replaced(saves, entries);
        collect(entries);
    }
    if (fs::exists(request)) {
        std::ifstream in(request);
        std::string name;
        std::getline(in, name);
        if (name.starts_with("\xef\xbb\xbf"))
            name.erase(0, 3);
        recover(entries, saves, name, incomplete);
        return;
    }
    if (!incomplete) {
        auto config = settings(plugins);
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
        check(WaitForSingleObject(game.h, INFINITE) == WAIT_OBJECT_0, "game wait failed");
        DWORD code;
        check(GetExitCodeProcess(game.h, &code) && code == 0, "unclean exit, skipping");
        run(root, plugins);
        return 0;
    } catch (const std::exception &e) {
        log(plugins, e.what());
        return 1;
    }
}
#endif
